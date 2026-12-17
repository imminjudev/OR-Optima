package com.oroptima.backend.service;

import com.fasterxml.jackson.core.JsonProcessingException;
import com.fasterxml.jackson.databind.JsonNode;
import com.fasterxml.jackson.databind.ObjectMapper;
import com.fasterxml.jackson.databind.node.ArrayNode;
import com.fasterxml.jackson.databind.node.ObjectNode;

import com.oroptima.backend.dto.DynamicRescheduleRequest;
import com.oroptima.backend.dto.DynamicRevisionDetail;

import com.oroptima.backend.dto.HistoryDtos.ExperimentDetail;
import com.oroptima.backend.dto.HistoryDtos.DatasetDetail;
import com.oroptima.backend.dto.HistoryDtos.PageResponse;

import com.oroptima.backend.entity.DynamicRevision;
import com.oroptima.backend.entity.ExperimentStatus;
import com.oroptima.backend.entity.SchedulingExperiment;

import com.oroptima.backend.repository.DynamicRevisionRepository;
import com.oroptima.backend.repository.SchedulingExperimentRepository;

import com.oroptima.backend.validation.ProblemValidator;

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
import java.io.InputStream;

import java.nio.charset.StandardCharsets;

import java.nio.file.Files;
import java.nio.file.Path;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

import java.util.concurrent.Semaphore;
import java.util.concurrent.TimeUnit;

@Service
public class DynamicRescheduleService {

    private static final Logger log =
            LoggerFactory.getLogger(
                    DynamicRescheduleService.class
            );

    private static final long MAX_WORKLOAD = 1_000_000L;

    private final ObjectMapper mapper;

    private final ExperimentHistoryService historyService;

    private final DynamicRevisionRepository revisionRepository;

    private final SchedulingExperimentRepository experimentRepository;

    private final ProblemValidator problemValidator;

    private final TransactionTemplate transactionTemplate;

    private final Path projectRoot;

    private final Path executable;

    private final int timeoutSeconds;

    private final Semaphore executionPermit =
            new Semaphore(1, true);

    private record Source(

            Long experimentId,

            Long parentRevisionId,

            String problemId,

            JsonNode problem,

            JsonNode baseline,

            int currentTime

    ) {
    }

    public DynamicRescheduleService(

            ObjectMapper mapper,

            ExperimentHistoryService historyService,

            DynamicRevisionRepository revisionRepository,

            SchedulingExperimentRepository experimentRepository,

            ProblemValidator problemValidator,

            PlatformTransactionManager transactionManager,

            @Value("${oroptima.solver.project-root}")
            String projectRoot,

            @Value("${oroptima.solver.cpp-timeout-seconds}")
            int timeoutSeconds
    ) {

        this.mapper = mapper;

        this.historyService = historyService;

        this.revisionRepository = revisionRepository;

        this.experimentRepository = experimentRepository;

        this.problemValidator = problemValidator;

        this.transactionTemplate =
                new TransactionTemplate(transactionManager);

        this.projectRoot = Path.of(projectRoot)
                .toAbsolutePath()
                .normalize();

        this.executable = this.projectRoot.resolve(
                "engine/build-release/oroptima_reschedule"
        );

        this.timeoutSeconds = timeoutSeconds;
    }

    public boolean isAvailable() {

        return Files.isRegularFile(executable)
                && Files.isExecutable(executable);
    }

    // 최초 재스케줄링
    public DynamicRevisionDetail start(

            Long experimentId,

            DynamicRescheduleRequest request
    ) {

        request.validate();

        ExperimentDetail experiment =
                historyService.experiment(experimentId);

        if (experiment.experiment().status()
                != ExperimentStatus.COMPLETED) {

            throw new ResponseStatusException(

                    HttpStatus.CONFLICT,

                    "Source experiment is not completed"
            );
        }

        JsonNode baseline = experiment.result();

        if (baseline == null
                || !baseline.path("verified").asBoolean(false)

                || !baseline.path("schedule")
                        .path("entries")
                        .isArray()

                || (!"FEASIBLE".equals(
                        baseline.path("status").asText()
                )
                && !"OPTIMAL".equals(
                        baseline.path("status").asText()
                ))

                || baseline.has("currentTime")

                || !experiment.experiment().problemId().equals(
                        baseline.path("problemId").asText()
                )) {

            throw new ResponseStatusException(

                    HttpStatus.CONFLICT,

                    "Source experiment has no verified static schedule"
            );
        }

        DatasetDetail dataset =
                historyService.dataset(

                        experiment.experiment().datasetId()
                );

        Source source = new Source(

                experimentId,

                null,

                experiment.experiment().problemId(),

                dataset.problemDocument(),

                baseline,

                0
        );

        return execute(source, request);
    }

    // 이전 재스케줄링 결과에서 이어서 실행
    public DynamicRevisionDetail continueFrom(

            Long revisionId,

            DynamicRescheduleRequest request
    ) {

        request.validate();

        DynamicRevisionDetail previous = get(revisionId);

        JsonNode result = previous.result();

        if (!result.path("verified").asBoolean(false)
                || !result.path("problemDocument").isObject()
                || !result.path("currentTime").isIntegralNumber()
                || !"dynamic".equals(
                        result.path("algorithm").asText()
                )) {

            throw new ResponseStatusException(

                    HttpStatus.CONFLICT,

                    "Invalid previous dynamic result"
            );
        }

        Source source = new Source(

                previous.experimentId(),

                revisionId,

                result.path("problemId").asText(),

                result.path("problemDocument"),

                result,

                result.path("currentTime").asInt()
        );

        return execute(source, request);
    }

    private DynamicRevisionDetail execute(

            Source source,

            DynamicRescheduleRequest request
    ) {

        validateEvent(source, request);

        if (!isAvailable()) {

            throw new ResponseStatusException(

                    HttpStatus.SERVICE_UNAVAILABLE,

                    "Dynamic rescheduler is not available"
            );
        }

        if (!executionPermit.tryAcquire()) {

            throw new ResponseStatusException(

                    HttpStatus.TOO_MANY_REQUESTS,

                    "Another dynamic rescheduling request is running"
            );
        }

        try {

            JsonNode result = runProcess(

                    source,

                    request
            );

            validateResult(

                    source,

                    request,

                    result
            );

            return saveResult(

                    source,

                    result
            );

        } finally {

            executionPermit.release();
        }
    }

    // 이벤트 및 현재 일정의 상태 검증
    private void validateEvent(

            Source source,

            DynamicRescheduleRequest request
    ) {

        JsonNode event = request.event();

        JsonNode problem = source.problem().path("problem");

        JsonNode surgeries = problem.path("surgeries");

        if (!surgeries.isArray()
                || !source.problemId().equals(
                        problem.path("id").asText()
                )) {

            throw new ResponseStatusException(
                    HttpStatus.CONFLICT,
                    "Invalid stored problem"
            );
        }

        int now = event.path("occurredAt").asInt();

        int horizon =
                problem.path("horizonMinutes").asInt();

        if (now < source.currentTime()) {

            throw new IllegalArgumentException(
                    "Event occurs before current simulation time"
            );
        }

        if (now > horizon) {

            throw new IllegalArgumentException(
                    "Event exceeds planning horizon"
            );
        }

        String type = event.path("type").asText();

        int surgeryCount = surgeries.size();

        if ("emergencyArrival".equals(type)) {

            surgeryCount++;

            // 복사한 문제에 응급 수술을 추가하고
            // 기존 문제 검증기를 재사용한다.
            ObjectNode copy = source.problem().deepCopy();

            ArrayNode copiedSurgeries =
                    (ArrayNode) copy.path("problem")
                            .path("surgeries");

            ObjectNode emergency =
                    (ObjectNode) event.path("surgery").deepCopy();

            emergency.put("priority", "Emergency");

            emergency.put("releaseTime", now);

            copiedSurgeries.add(emergency);

            problemValidator.validate(copy, "sa");

        } else {

            String surgeryId =
                    event.path("surgeryId").asText();

            int extra =
                    event.path("additionalMinutes").asInt();

            JsonNode entries = source.baseline()
                    .path("schedule")
                    .path("entries");

            boolean ongoing = false;

            for (JsonNode entry : entries) {

                if (!surgeryId.equals(
                        entry.path("surgeryId").asText()
                )) {

                    continue;
                }

                int start = entry.path("start").asInt();

                int end = entry.path("end").asInt();

                ongoing = start < now && now < end;

                if ((long) end + extra > horizon) {

                    throw new IllegalArgumentException(
                            "Delay exceeds planning horizon"
                    );
                }

                break;
            }

            if (!ongoing) {

                throw new IllegalArgumentException(
                        "Delay target must be an ongoing surgery"
                );
            }
        }

        if ((long) surgeryCount * request.budget()
                > MAX_WORKLOAD) {

            throw new IllegalArgumentException(
                    "surgeries * budget exceeds workload limit"
            );
        }
    }

    // C++ 동적 재스케줄링 CLI 호출
    private JsonNode runProcess(

            Source source,

            DynamicRescheduleRequest request
    ) {

        Path workDir = null;

        Process process = null;

        try {

            workDir = Files.createTempDirectory(
                    "oroptima-dynamic-"
            );

            Path problemFile =
                    workDir.resolve("problem.json");

            Path baselineFile =
                    workDir.resolve("baseline.json");

            Path eventFile =
                    workDir.resolve("event.json");

            Path resultFile =
                    workDir.resolve("result.json");

            Path stdoutFile =
                    workDir.resolve("stdout.log");

            Path stderrFile =
                    workDir.resolve("stderr.log");

            mapper.writeValue(
                    baselineFile.toFile(),
                    source.baseline()
            );

            mapper.writeValue(
                    eventFile.toFile(),
                    request.event()
            );

            List<String> command = new ArrayList<>();

            command.add(executable.toString());

            if (source.parentRevisionId() == null) {

                mapper.writeValue(
                        problemFile.toFile(),
                        source.problem()
                );

                command.add(problemFile.toString());

            } else {

                command.add("--continue");
            }

            command.add(baselineFile.toString());

            command.add(eventFile.toString());

            command.add(resultFile.toString());

            command.add(String.valueOf(request.budget()));

            command.add(String.valueOf(request.seed()));

            command.add(
                    String.valueOf(request.stabilityWeight())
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

                        "Dynamic rescheduling timed out"
                );
            }

            if (process.exitValue() != 0) {

                String message;

                try (
                        InputStream stream =
                                Files.newInputStream(stderrFile)
                ) {

                    message = new String(

                            stream.readNBytes(8192),

                            StandardCharsets.UTF_8
                    );
                }

                log.warn(

                        "Dynamic rescheduler failed: {}",
                        message
                );

                if (message.startsWith(
                        "[ERROR] Frozen schedule infeasible after delay:"
                )) {

                    throw new ResponseStatusException(

                            HttpStatus.CONFLICT,

                            "Delay violates frozen resource constraints"
                    );
                }

                throw new ResponseStatusException(

                        HttpStatus.BAD_GATEWAY,

                        "Dynamic rescheduling process failed"
                );
            }

            if (!Files.isRegularFile(resultFile)) {

                throw new ResponseStatusException(

                        HttpStatus.BAD_GATEWAY,

                        "Rescheduler did not produce a result file"
                );
            }

            return mapper.readTree(
                    resultFile.toFile()
            );

        } catch (IOException exception) {

            throw new ResponseStatusException(

                    HttpStatus.BAD_GATEWAY,

                    "Dynamic rescheduling file or process error",

                    exception
            );

        } catch (InterruptedException exception) {

            Thread.currentThread().interrupt();

            throw new ResponseStatusException(

                    HttpStatus.SERVICE_UNAVAILABLE,

                    "Dynamic rescheduling interrupted",

                    exception
            );

        } finally {

            if (process != null && process.isAlive()) {

                process.destroyForcibly();
            }

            cleanup(workDir);
        }
    }

    // C++ 실행 결과 검증
    private void validateResult(

            Source source,

            DynamicRescheduleRequest request,

            JsonNode result
    ) {

        require(

                result != null && result.isObject(),

                "Invalid dynamic result"
        );

        require(

                result.path("schemaVersion").asInt(-1) == 1

                && "dynamic".equals(
                        result.path("algorithm").asText()
                )

                && "FEASIBLE".equals(
                        result.path("status").asText()
                )

                && result.path("verified").asBoolean(false)

                && result.path("hasSolution").asBoolean(false)

                && source.problemId().equals(
                        result.path("problemId").asText()
                ),

                "Invalid dynamic result metadata"
        );

        int now = request.event()
                .path("occurredAt")
                .asInt();

        require(

                result.path("currentTime").asInt(-1) == now

                && result.path("event").equals(request.event())

                && result.path("budget").asInt(-1)
                        == request.budget()

                && result.path("seed").asLong(-1)
                        == request.seed()

                && finite(result.path("stabilityWeight"))

                && result.path("stabilityWeight").asDouble()
                        == request.stabilityWeight(),

                "Dynamic configuration mismatch"
        );

        String type = request.event()
                .path("type")
                .asText();

        String affectedId =
                "surgeryDelay".equals(type)

                        ? request.event().path("surgeryId").asText()

                        : request.event().path("surgery")
                                .path("id").asText();

        require(

                affectedId.equals(
                        result.path("affectedSurgeryId").asText()
                ),

                "Affected surgery mismatch"
        );

        JsonNode updatedProblem =
                result.path("problemDocument").path("problem");

        JsonNode updatedSurgeries =
                updatedProblem.path("surgeries");

        int expectedCount = source.problem()
                .path("problem")
                .path("surgeries")
                .size();

        if ("emergencyArrival".equals(type)) {

            expectedCount++;
        }

        require(

                source.problemId().equals(
                        updatedProblem.path("id").asText()
                )

                && updatedSurgeries.isArray()

                && updatedSurgeries.size() == expectedCount,

                "Updated problem mismatch"
        );

        JsonNode schedule = result.path("schedule");

        require(

                source.problemId().equals(
                        schedule.path("instanceId").asText()
                ),

                "Updated schedule ID mismatch"
        );

        Map<String, JsonNode> before = entriesById(

                source.baseline().path("schedule")
        );

        Map<String, JsonNode> previous = entriesById(

                result.path("previousSchedule")
        );

        Map<String, JsonNode> after = entriesById(schedule);

        require(

                before.equals(previous),

                "Previous schedule mismatch"
        );

        JsonNode unassigned =
                result.path("unassignedSurgeryIds");

        require(

                unassigned.isArray()

                && result.path("assigned").asInt(-1)
                        == after.size()

                && result.path("unassigned").asInt(-1)
                        == unassigned.size()

                && after.size() + unassigned.size()
                        == expectedCount,

                "Invalid surgery counts"
        );

        // 이미 시작된 수술은 기존 배정을 유지해야 한다.
        for (Map.Entry<String, JsonNode> item : before.entrySet()) {

            JsonNode entry = item.getValue();

            if (entry.path("start").asInt() >= now) {

                continue;
            }

            ObjectNode expected = entry.deepCopy();

            if ("surgeryDelay".equals(type)
                    && item.getKey().equals(affectedId)) {

                expected.put(

                        "end",

                        entry.path("end").asInt()
                                + request.event()
                                        .path("additionalMinutes")
                                        .asInt()
                );
            }

            require(

                    expected.equals(after.get(item.getKey())),

                    "Frozen surgery was unexpectedly changed"
            );
        }

        JsonNode stability = result.path("stability");

        require(

                finite(result.path("objective"))

                && finite(result.path("combinedObjective"))

                && finite(stability.path("cost"))

                && stability.path("changedSurgeries")
                        .isIntegralNumber()

                && stability.path("changedSurgeries")
                        .asInt(-1) >= 0

                && finite(result.path("elapsedMs"))

                && result.path("elapsedMs").asDouble() >= 0,

                "Invalid dynamic objective or stability metrics"
        );

        double expectedObjective =

                result.path("objective").asDouble()

                + request.stabilityWeight()
                        * stability.path("cost").asDouble();

        require(

                approximatelyEqual(

                        result.path("combinedObjective").asDouble(),

                        expectedObjective
                ),

                "Combined objective mismatch"
        );

        int evaluations = result.path(
                "candidateEvaluations"
        ).asInt(-1);

        JsonNode trace = result.path("trace");

        require(

                evaluations >= 1

                && evaluations <= request.budget()

                && trace.isArray()

                && trace.size() == evaluations

                && "combined".equals(
                        result.path("traceObjective").asText()
                ),

                "Invalid dynamic convergence trace"
        );

        JsonNode last = trace.get(trace.size() - 1);

        require(

                finite(last.path("bestObjective"))

                && approximatelyEqual(

                        last.path("bestObjective").asDouble(),

                        result.path("combinedObjective").asDouble()
                ),

                "Dynamic convergence objective mismatch"
        );
    }

    private Map<String, JsonNode> entriesById(JsonNode schedule) {

        JsonNode entries = schedule.path("entries");

        require(entries.isArray(), "Invalid schedule entries");

        Map<String, JsonNode> result = new HashMap<>();

        for (JsonNode entry : entries) {

            String id = entry.path("surgeryId").asText();

            ObjectNode normalized =
                    mapper.createObjectNode();

            for (String field : List.of(

                    "surgeryId",

                    "roomId",

                    "surgeonId",

                    "nurseIds",

                    "equipmentIds",

                    "start",

                    "end"
            )) {

                require(
                        entry.has(field),
                        "Missing schedule field: " + field
                );

                normalized.set(field, entry.get(field));
            }

            require(

                    !id.isBlank()

                    && result.putIfAbsent(id, normalized) == null,

                    "Duplicate or invalid surgery ID"
            );
        }

        return result;
    }

    private boolean finite(JsonNode node) {

        return node.isNumber()

                && Double.isFinite(node.asDouble());
    }

    private boolean approximatelyEqual(
            double actual,
            double expected
    ) {

        if (!Double.isFinite(actual)
                || !Double.isFinite(expected)) {

            return false;
        }

        double scale = Math.max(
                1.0,
                Math.max(
                        Math.abs(actual),
                        Math.abs(expected)
                )
        );

        return Math.abs(actual - expected)
                <= 1e-8 * scale;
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

    // 결과 저장: 외부 프로세스 실행 이후 트랜잭션 시작
    private DynamicRevisionDetail saveResult(

            Source source,

            JsonNode result
    ) {

        return transactionTemplate.execute(status -> {

            SchedulingExperiment experiment =
                    experimentRepository.findById(
                            source.experimentId()
                    )

                    .orElseThrow(
                            () -> new ResponseStatusException(

                                    HttpStatus.NOT_FOUND,

                                    "Experiment not found"
                            )
                    );

            DynamicRevision parent = null;

            if (source.parentRevisionId() != null) {

                parent = findRevision(
                        source.parentRevisionId()
                );

                if (!parent.getExperiment().getId().equals(
                        experiment.getId()
                )) {

                    throw new ResponseStatusException(

                            HttpStatus.CONFLICT,

                            "Parent experiment mismatch"
                    );
                }
            }

            DynamicRevision revision = new DynamicRevision(

                    experiment,

                    parent,

                    result.path("event")
                            .path("type")
                            .asText(),

                    result.path("currentTime").asInt(),

                    result.path("objective").asDouble(),

                    result.path("combinedObjective").asDouble(),

                    result.path("stability")
                            .path("changedSurgeries")
                            .asInt(),

                    result.toString()
            );

            DynamicRevision saved =
                    revisionRepository.saveAndFlush(revision);

            return toDetail(saved);
        });
    }

    public DynamicRevisionDetail get(Long revisionId) {

        return transactionTemplate.execute(

                status -> toDetail(
                        findRevision(revisionId)
                )
        );
    }

    @Transactional(readOnly = true)
    public PageResponse<DynamicRevisionRepository.Summary> list(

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

                revisionRepository.findSummaries(

                        experimentId,

                        PageRequest.of(page, size)
                )
        );
    }

    private DynamicRevision findRevision(Long revisionId) {

        return revisionRepository.findById(revisionId)

                .orElseThrow(

                        () -> new ResponseStatusException(

                                HttpStatus.NOT_FOUND,

                                "Dynamic revision not found: "
                                        + revisionId
                        )
                );
    }

    private DynamicRevisionDetail toDetail(

            DynamicRevision revision
    ) {

        try {

            JsonNode result =
                    mapper.readTree(revision.getResultJson());

            Long parentId = revision.getParent() == null

                    ? null

                    : revision.getParent().getId();

            return new DynamicRevisionDetail(

                    revision.getId(),

                    revision.getExperiment().getId(),

                    parentId,

                    revision.getCreatedAt(),

                    result
            );

        } catch (JsonProcessingException exception) {

            throw new IllegalStateException(

                    "Invalid stored dynamic revision JSON",

                    exception
            );
        }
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

                    "Dynamic working directory cleanup failed: {}",

                    workDir
            );
        }
    }
}