package com.oroptima.backend.service;

import com.fasterxml.jackson.core.JsonProcessingException;
import com.fasterxml.jackson.databind.JsonNode;
import com.fasterxml.jackson.databind.ObjectMapper;

import com.oroptima.backend.dto.SimulationRequest;
import com.oroptima.backend.dto.SimulationDetail;

import com.oroptima.backend.dto.HistoryDtos.DatasetDetail;
import com.oroptima.backend.dto.HistoryDtos.ExperimentDetail;
import com.oroptima.backend.dto.HistoryDtos.PageResponse;

import com.oroptima.backend.entity.ExperimentStatus;
import com.oroptima.backend.entity.SimulationEvaluation;
import com.oroptima.backend.entity.SchedulingExperiment;

import com.oroptima.backend.repository.SimulationEvaluationRepository;
import com.oroptima.backend.repository.SchedulingExperimentRepository;

import org.slf4j.Logger;
import org.slf4j.LoggerFactory;

import org.springframework.beans.factory.annotation.Value;

import org.springframework.data.domain.PageRequest;

import org.springframework.http.HttpStatus;

import org.springframework.stereotype.Service;

import org.springframework.transaction.PlatformTransactionManager;
import org.springframework.transaction.annotation.Transactional;
import org.springframework.transaction.support.TransactionTemplate;

import org.springframework.web.server.ResponseStatusException;

import java.io.IOException;

import java.nio.file.Files;
import java.nio.file.Path;

import java.util.ArrayList;
import java.util.List;

import java.util.concurrent.Semaphore;
import java.util.concurrent.TimeUnit;

@Service
public class SimulationService {

    private static final Logger log =
            LoggerFactory.getLogger(SimulationService.class);

    private static final long MAX_WORKLOAD = 1_000_000L;

    private static final List<String> DISTRIBUTIONS = List.of(

            "objective",

            "executedSurgeries",
            "cancelledSurgeries",
            "unassignedSurgeries",
            "unassignedEmergency",

            "totalStartDelayMinutes",
            "maxStartDelayMinutes",

            "totalFinishDelayMinutes",
            "maxFinishDelayMinutes",

            "overtimeMinutes",

            "electiveWaitingMinutes",
            "emergencyWaitingMinutes",

            "makespanMinutes",
            "utilizationPercent",
            "completionPercent"
    );

    private static final List<String> PROBABILITIES = List.of(

            "anyCancellationProbability",

            "anyStartDelayProbability",

            "anyFinishDelayProbability",

            "anyDelayProbability",

            "anyOvertimeProbability",

            "anyUnassignedEmergencyProbability",

            "allSurgeriesCompletedProbability",

            "allPlannedExecutedProbability"
    );

    private final ObjectMapper mapper;

    private final ExperimentHistoryService historyService;

    private final SimulationEvaluationRepository simulationRepository;

    private final SchedulingExperimentRepository experimentRepository;

    private final TransactionTemplate transactionTemplate;

    private final Path projectRoot;

    private final Path executable;

    private final int timeoutSeconds;

    private final Semaphore executionPermit =
            new Semaphore(1, true);

    public SimulationService(

            ObjectMapper mapper,

            ExperimentHistoryService historyService,

            SimulationEvaluationRepository simulationRepository,

            SchedulingExperimentRepository experimentRepository,

            PlatformTransactionManager transactionManager,

            @Value("${oroptima.solver.project-root}")
            String projectRoot,

            @Value("${oroptima.solver.cpp-timeout-seconds}")
            int timeoutSeconds
    ) {

        this.mapper = mapper;

        this.historyService = historyService;

        this.simulationRepository = simulationRepository;

        this.experimentRepository = experimentRepository;

        this.transactionTemplate =
                new TransactionTemplate(transactionManager);

        this.projectRoot = Path.of(projectRoot)
                .toAbsolutePath()
                .normalize();

        this.executable = this.projectRoot.resolve(
                "engine/build-release/oroptima_simulate"
        );

        this.timeoutSeconds = timeoutSeconds;
    }

    public boolean isAvailable() {

        return Files.isRegularFile(executable)
                && Files.isExecutable(executable);
    }

    // 시뮬레이션 실행 및 저장
    public SimulationDetail evaluate(
            Long experimentId,
            SimulationRequest request
    ) {

        request.validate();

        ExperimentDetail source =
                historyService.experiment(experimentId);

        validateSource(source, request);

        DatasetDetail dataset =
                historyService.dataset(
                        source.experiment().datasetId()
                );

        JsonNode problem = dataset.problemDocument();

        JsonNode surgeries = problem.path("problem")
                .path("surgeries");

        if (!surgeries.isArray()) {

            throw new ResponseStatusException(
                    HttpStatus.CONFLICT,
                    "Stored problem is invalid"
            );
        }

        long workload =
                (long) surgeries.size() * request.trials();

        if (workload > MAX_WORKLOAD) {

            throw new IllegalArgumentException(
                    "surgeries * trials must not exceed "
                            + MAX_WORKLOAD
            );
        }

        if (!isAvailable()) {

            throw new ResponseStatusException(
                    HttpStatus.SERVICE_UNAVAILABLE,
                    "Monte Carlo simulator is not available"
            );
        }

        if (!executionPermit.tryAcquire()) {

            throw new ResponseStatusException(
                    HttpStatus.TOO_MANY_REQUESTS,
                    "Another simulation is running"
            );
        }

        try {

            log.info(
                    "Simulation started: experiment={}, trials={}, seed={}",
                    experimentId,
                    request.trials(),
                    request.seed()
            );

            JsonNode result = runSimulation(

                    problem,

                    source.result(),

                    request
            );

            validateResult(
                    result,
                    source,
                    request
            );

            // 외부 프로세스 실행이 완료된 뒤 짧은 DB 트랜잭션 수행
            SimulationDetail saved =
                    transactionTemplate.execute(status -> {

                        SchedulingExperiment experiment =
                                experimentRepository.findById(experimentId)

                                        .orElseThrow(
                                                () -> new ResponseStatusException(
                                                        HttpStatus.NOT_FOUND,
                                                        "Experiment not found: "
                                                                + experimentId
                                                )
                                        );

                        JsonNode objective = result.path("summary")
                                .path("objective");

                        SimulationEvaluation evaluation =
                                new SimulationEvaluation(

                                        experiment,

                                        request.trials(),

                                        request.seed(),

                                        objective.path("mean").asDouble(),

                                        objective.path("p95").asDouble(),

                                        result.path("risk")
                                                .path("anyCancellationProbability")
                                                .asDouble(),

                                        result.toString()
                                );

                        SimulationEvaluation entity =
                                simulationRepository.saveAndFlush(
                                        evaluation
                                );

                        return new SimulationDetail(

                                entity.getId(),

                                experimentId,

                                entity.getCreatedAt(),

                                result
                        );
                    });

            log.info(
                    "Simulation completed: experiment={}",
                    experimentId
            );

            return saved;

        } finally {

            executionPermit.release();
        }
    }

    // 기존 실험 결과 검증
    private void validateSource(
            ExperimentDetail source,
            SimulationRequest request
    ) {

        if (source.experiment().status()
                != ExperimentStatus.COMPLETED) {

            throw new ResponseStatusException(
                    HttpStatus.CONFLICT,
                    "Source experiment is not completed"
            );
        }

        JsonNode result = source.result();

        if (result == null
                || !result.isObject()

                || !result.path("verified").asBoolean(false)

                || !result.path("schedule")
                        .path("entries")
                        .isArray()

                || !source.experiment().problemId().equals(
                        result.path("problemId").asText()
                )

                || !source.experiment().algorithm().equals(
                        result.path("algorithm").asText()
                )

                || (!"FEASIBLE".equals(result.path("status").asText())
                && !"OPTIMAL".equals(result.path("status").asText()))) {

            throw new ResponseStatusException(
                    HttpStatus.CONFLICT,
                    "Source experiment has no verified schedule"
            );
        }

        if (result.has("currentTime")
                || "dynamic".equals(
                        result.path("algorithm").asText()
                )) {

            throw new ResponseStatusException(
                    HttpStatus.CONFLICT,
                    "A static scheduling result is required"
            );
        }

        // Robust SA 학습 시나리오와 평가 시나리오의 시드 분리
        if ("robust-sa".equals(
                source.experiment().algorithm()
        )) {

            JsonNode trainingSeed = result.path("robustness")
                    .path("scenarioSeed");

            if (!trainingSeed.isIntegralNumber()
                    || !trainingSeed.canConvertToLong()) {

                throw new ResponseStatusException(
                        HttpStatus.CONFLICT,
                        "Robust training seed is missing"
                );
            }

            if (trainingSeed.asLong() == request.seed()) {

                throw new IllegalArgumentException(
                        "Evaluation seed must differ from robust training seed"
                );
            }
        }
    }

    // C++ 몬테카를로 실행
    private JsonNode runSimulation(

            JsonNode problem,

            JsonNode solution,

            SimulationRequest request
    ) {

        Path workDir = null;

        Process process = null;

        try {

            workDir = Files.createTempDirectory(
                    "oroptima-simulation-"
            );

            Path problemFile =
                    workDir.resolve("problem.json");

            Path solutionFile =
                    workDir.resolve("solution.json");

            Path resultFile =
                    workDir.resolve("result.json");

            Path stdoutFile =
                    workDir.resolve("stdout.log");

            Path stderrFile =
                    workDir.resolve("stderr.log");

            mapper.writeValue(
                    problemFile.toFile(),
                    problem
            );

            mapper.writeValue(
                    solutionFile.toFile(),
                    solution
            );

            List<String> command = new ArrayList<>(

                    List.of(

                            executable.toString(),

                            problemFile.toString(),

                            solutionFile.toString(),

                            resultFile.toString()
                    )
            );

            command.addAll(
                    request.cliArguments()
            );

            ProcessBuilder builder =
                    new ProcessBuilder(command);

            builder.directory(projectRoot.toFile());

            builder.redirectOutput(stdoutFile.toFile());

            builder.redirectError(stderrFile.toFile());

            builder.environment().remove(
                    "OROPTIMA_DB_PASSWORD"
            );

            builder.environment().remove(
                    "SPRING_DATASOURCE_PASSWORD"
            );

            process = builder.start();

            boolean finished = process.waitFor(
                    timeoutSeconds,
                    TimeUnit.SECONDS
            );

            if (!finished) {

                process.destroyForcibly();

                process.waitFor(
                        5,
                        TimeUnit.SECONDS
                );

                throw new ResponseStatusException(
                        HttpStatus.GATEWAY_TIMEOUT,
                        "Simulation execution timed out"
                );
            }

            if (process.exitValue() != 0) {

                log.warn(
                        "Monte Carlo process failed: exitCode={}",
                        process.exitValue()
                );

                throw new ResponseStatusException(
                        HttpStatus.BAD_GATEWAY,
                        "Simulation process failed"
                );
            }

            if (!Files.isRegularFile(resultFile)) {

                throw new ResponseStatusException(
                        HttpStatus.BAD_GATEWAY,
                        "Simulator did not produce a result file"
                );
            }

            return mapper.readTree(
                    resultFile.toFile()
            );

        } catch (IOException exception) {

            log.error(
                    "Simulation process error",
                    exception
            );

            throw new ResponseStatusException(
                    HttpStatus.BAD_GATEWAY,
                    "Simulation file or process error",
                    exception
            );

        } catch (InterruptedException exception) {

            Thread.currentThread().interrupt();

            throw new ResponseStatusException(
                    HttpStatus.SERVICE_UNAVAILABLE,
                    "Simulation execution interrupted",
                    exception
            );

        } finally {

            if (process != null && process.isAlive()) {

                process.destroyForcibly();
            }

            cleanup(workDir);
        }
    }

    // 반환된 시뮬레이션 JSON 검증
    private void validateResult(

            JsonNode result,

            ExperimentDetail source,

            SimulationRequest request
    ) {

        require(
                result != null && result.isObject(),
                "Invalid simulation response"
        );

        require(

                result.path("schemaVersion").asInt(-1) == 1

                && "monte-carlo".equals(
                        result.path("simulationType").asText()
                )

                && "right-shift-offline".equals(
                        result.path("executionPolicy").asText()
                )

                && "COMPLETED".equals(
                        result.path("status").asText()
                )

                && result.path("verified").asBoolean(false),

                "Invalid simulation metadata"
        );

        require(

                source.experiment().problemId().equals(
                        result.path("problemId").asText()
                )

                && source.experiment().algorithm().equals(
                        result.path("algorithm").asText()
                ),

                "Simulation source mismatch"
        );

        JsonNode config = result.path("config");

        require(

                config.path("trials").isIntegralNumber()

                && config.path("trials").asInt(-1)
                        == request.trials()

                && config.path("seed").isIntegralNumber()

                && config.path("seed").canConvertToLong()

                && config.path("seed").asLong(-1)
                        == request.seed(),

                "Simulation configuration mismatch"
        );

        JsonNode uncertainty = config.path("uncertainty");

        require(

                sameNumber(
                        uncertainty.path("generalSurgeryCv"),
                        request.generalSurgeryCv()
                )

                && sameNumber(
                        uncertainty.path("orthopedicsCv"),
                        request.orthopedicsCv()
                )

                && sameNumber(
                        uncertainty.path("cardiacSurgeryCv"),
                        request.cardiacSurgeryCv()
                ),

                "Simulation uncertainty configuration mismatch"
        );

        JsonNode trials = result.path("trials");

        require(

                result.path("completedTrials").isIntegralNumber()

                && result.path("completedTrials").asInt(-1)
                        == request.trials()

                && trials.isArray()

                && trials.size() == request.trials(),

                "Simulation trial count mismatch"
        );

        for (int i = 0; i < trials.size(); i++) {

            JsonNode trial = trials.get(i);

            require(

                    trial.path("trial").asInt(-1) == i + 1

                    && finiteNumber(
                            trial.path("objective")
                    ),

                    "Invalid trial result"
            );
        }

        require(

                finiteNumber(
                        result.path("planned").path("objective")
                )

                && finiteNumber(result.path("elapsedMs"))

                && result.path("elapsedMs").asDouble() >= 0.0,

                "Invalid planned objective or runtime"
        );

        JsonNode summary = result.path("summary");

        for (String metric : DISTRIBUTIONS) {

            validateDistribution(
                    summary.path(metric),
                    request.trials()
            );
        }

        JsonNode risk = result.path("risk");

        for (String metric : PROBABILITIES) {

            require(
                    validProbability(risk.path(metric)),
                    "Invalid risk metric: " + metric
            );
        }

        JsonNode fraction =
                risk.path("cancelledSurgeryFraction");

        require(

                fraction.isNull()
                        || validProbability(fraction),

                "Invalid cancellation fraction"
        );
    }

    private void validateDistribution(
            JsonNode distribution,
            int expectedCount
    ) {

        require(

                distribution.isObject()

                && distribution.path("count").isIntegralNumber()

                && distribution.path("count").asInt(-1)
                        == expectedCount,

                "Invalid distribution count"
        );

        for (String field : List.of(
                "mean",
                "minimum",
                "maximum",
                "p50",
                "p95"
        )) {

            require(

                    finiteNumber(distribution.path(field)),

                    "Invalid distribution field: " + field
            );
        }

        JsonNode deviation =
                distribution.path("sampleStdDev");

        boolean validDeviation =
                expectedCount == 1
                        ? deviation.isNull()
                        : finiteNumber(deviation)
                            && deviation.asDouble() >= 0.0;

        require(

                validDeviation,

                "Invalid sample standard deviation"
        );
    }

    private boolean finiteNumber(JsonNode node) {

        return node.isNumber()
                && Double.isFinite(node.asDouble());
    }

    private boolean sameNumber(
            JsonNode node,
            double expected
    ) {

        return finiteNumber(node)
                && node.asDouble() == expected;
    }

    private boolean validProbability(JsonNode node) {

        return finiteNumber(node)

                && node.asDouble() >= 0.0

                && node.asDouble() <= 1.0;
    }

    private void require(
            boolean condition,
            String message
    ) {

        if (!condition) {

            throw new ResponseStatusException(
                    HttpStatus.BAD_GATEWAY,
                    message
            );
        }
    }

    // 시뮬레이션 상세 조회
    @Transactional(readOnly = true)
    public SimulationDetail get(Long simulationId) {

        SimulationEvaluation evaluation =
                simulationRepository.findById(simulationId)

                        .orElseThrow(
                                () -> new ResponseStatusException(
                                        HttpStatus.NOT_FOUND,
                                        "Simulation not found: "
                                                + simulationId
                                )
                        );

        try {

            JsonNode result =
                    mapper.readTree(evaluation.getResultJson());

            return new SimulationDetail(

                    evaluation.getId(),

                    evaluation.getExperiment().getId(),

                    evaluation.getCreatedAt(),

                    result
            );

        } catch (JsonProcessingException exception) {

            throw new IllegalStateException(
                    "Invalid stored simulation JSON",
                    exception
            );
        }
    }

    // 특정 실험의 시뮬레이션 목록 조회
    @Transactional(readOnly = true)
    public PageResponse<SimulationEvaluationRepository.Summary> list(

            Long experimentId,

            int page,

            int size
    ) {

        if (page < 0 || size < 1 || size > 100) {

            throw new IllegalArgumentException(
                    "Invalid pagination parameters"
            );
        }

        if (!experimentRepository.existsById(experimentId)) {

            throw new ResponseStatusException(
                    HttpStatus.NOT_FOUND,
                    "Experiment not found: " + experimentId
            );
        }

        return PageResponse.from(

                simulationRepository.findSummaries(

                        experimentId,

                        PageRequest.of(page, size)
                )
        );
    }

    private void cleanup(Path workDir) {

        if (workDir == null) {

            return;
        }

        try {

            List<Path> files;

            try (var stream = Files.list(workDir)) {

                files = stream.toList();
            }

            for (Path file : files) {

                Files.deleteIfExists(file);
            }

            Files.deleteIfExists(workDir);

        } catch (IOException exception) {

            log.warn(
                    "Simulation directory cleanup failed: {}",
                    workDir
            );
        }
    }
}