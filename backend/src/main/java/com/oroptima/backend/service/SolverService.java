package com.oroptima.backend.service;

import com.fasterxml.jackson.databind.JsonNode;
import com.fasterxml.jackson.databind.ObjectMapper;
import com.fasterxml.jackson.databind.node.ObjectNode;

import com.oroptima.backend.exception.SolverTimeoutException;

import org.springframework.beans.factory.annotation.Value;
import org.springframework.stereotype.Service;

import java.io.IOException;
import java.io.InputStream;

import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;

import java.util.List;
import java.util.Set;
import java.util.concurrent.TimeUnit;

@Service
public class SolverService {

    private static final Set<String> CPP_ALGORITHMS =
            Set.of(
                    "fifo",
                    "spt",
                    "priority",
                    "greedy",
                    "sa",
                    "ga",
                    "ga-ls",
                    "robust-sa"
            );

    // 현재 C++ Robust SA의 기본 설정
    private static final int ROBUST_SCENARIOS = 32;

    private static final int ROBUST_SCENARIO_SEED = 4242;

    private final ObjectMapper mapper;

    private final Path projectRoot;

    private final Path cppExecutable;
    private final Path exactVerifier;

    private final Path pythonExecutable;
    private final Path exactScript;

    private final int cppTimeoutSeconds;

    public SolverService(
            ObjectMapper mapper,

            @Value("${oroptima.solver.project-root}")
            String projectRoot,

            @Value("${oroptima.solver.python}")
            String pythonPath,

            @Value("${oroptima.solver.cpp-timeout-seconds}")
            int cppTimeoutSeconds
    ) {

        this.mapper = mapper;

        this.projectRoot = Path.of(projectRoot)
                .toAbsolutePath()
                .normalize();

        this.cppExecutable = this.projectRoot.resolve(
                "engine/build-release/oroptima_solve"
        );

        this.exactVerifier = this.projectRoot.resolve(
                "engine/build-release/oroptima_verify_exact"
        );

        this.pythonExecutable = Path.of(pythonPath)
                .toAbsolutePath()
                .normalize();

        this.exactScript = this.projectRoot.resolve(
                "research/exact_solver/solve_main.py"
        );

        this.cppTimeoutSeconds = cppTimeoutSeconds;
    }

    // ========================================
    // 알고리즘 실행 파일 확인
    // ========================================

    public boolean isAvailable(String algorithm) {

        if (CPP_ALGORITHMS.contains(algorithm)) {

            return Files.isRegularFile(cppExecutable)
                    && Files.isExecutable(cppExecutable);
        }

        if ("cp-sat".equals(algorithm)) {

            return Files.isRegularFile(pythonExecutable)
                    && Files.isExecutable(pythonExecutable)
                    && Files.isRegularFile(exactScript)
                    && Files.isRegularFile(exactVerifier)
                    && Files.isExecutable(exactVerifier);
        }

        return false;
    }

    public boolean allAvailable() {

        return isAvailable("fifo")
                && isAvailable("cp-sat");
    }

    // ========================================
    // 통합 알고리즘 실행
    // ========================================

    public ObjectNode solve(
            String problemJson,
            String algorithm,
            int budget,
            int seed,
            int timeLimitSeconds,
            int workers
    ) {

        validateArguments(
                algorithm,
                budget,
                seed,
                timeLimitSeconds,
                workers
        );

        if (!isAvailable(algorithm)) {

            throw new IllegalStateException(
                    "Solver is not available: " + algorithm
            );
        }

        Path workDir = null;

        try {

            // 1. 입력 JSON 확인
            JsonNode input =
                    mapper.readTree(problemJson);

            if (input == null
                    || !input.path("schemaVersion")
                            .isIntegralNumber()
                    || input.path("schemaVersion")
                            .asInt() != 1
                    || !input.path("problem")
                            .isObject()
                    || !input.path("problem")
                            .path("id")
                            .isTextual()
                    || !input.path("problem")
                            .path("surgeries")
                            .isArray()) {

                throw new IllegalArgumentException(
                        "Invalid problem JSON"
                );
            }

            String problemId =
                    input.path("problem")
                            .path("id")
                            .asText();

            int totalSurgeries =
                    input.path("problem")
                            .path("surgeries")
                            .size();

            // 2. 실행별 임시 디렉토리 생성
            workDir = Files.createTempDirectory(
                    "oroptima-solver-"
            );

            Path inputFile =
                    workDir.resolve("problem.json");

            Path outputFile =
                    workDir.resolve("result.json");

            Path stdoutFile =
                    workDir.resolve("stdout.log");

            Path stderrFile =
                    workDir.resolve("stderr.log");

            Files.writeString(
                    inputFile,
                    problemJson,
                    StandardCharsets.UTF_8
            );

            int exitCode;

            // 3. Python CP-SAT 실행
            if ("cp-sat".equals(algorithm)) {

                exitCode = runProcess(

                        List.of(
                                pythonExecutable.toString(),

                                exactScript.toString(),

                                inputFile.toString(),

                                outputFile.toString(),

                                "--time-limit",
                                String.valueOf(timeLimitSeconds),

                                "--workers",
                                String.valueOf(workers),

                                "--seed",
                                String.valueOf(seed)
                        ),

                        stdoutFile,

                        stderrFile,

                        timeLimitSeconds + 30
                );

                // CP-SAT 종료 코드 2는 해를 반환하지 못한 경우
                if (exitCode != 0 && exitCode != 2) {

                    throw processFailure(
                            algorithm,
                            exitCode,
                            stderrFile
                    );
                }
            }

            // 4. C++ 스케줄러 실행
            // robust-sa도 기존 CLI 인터페이스를 사용한다.
            else {

                exitCode = runProcess(

                        List.of(
                                cppExecutable.toString(),

                                inputFile.toString(),

                                algorithm,

                                outputFile.toString(),

                                String.valueOf(budget),

                                String.valueOf(seed)
                        ),

                        stdoutFile,

                        stderrFile,

                        cppTimeoutSeconds
                );

                if (exitCode != 0) {

                    throw processFailure(
                            algorithm,
                            exitCode,
                            stderrFile
                    );
                }
            }

            // 5. 실행 결과 JSON 읽기
            if (!Files.isRegularFile(outputFile)) {

                throw new IllegalStateException(
                        "Solver did not produce a result file"
                );
            }

            JsonNode document =
                    mapper.readTree(outputFile.toFile());

            if (!(document instanceof ObjectNode result)) {

                throw new IllegalStateException(
                        "Invalid solver result JSON"
                );
            }

            String expectedAlgorithm =
                    "cp-sat".equals(algorithm)
                            ? "CP-SAT"
                            : algorithm;

            if (result.path("schemaVersion").asInt(-1) != 1
                    || !problemId.equals(
                            result.path("problemId").asText()
                    )
                    || !expectedAlgorithm.equals(
                            result.path("algorithm").asText()
                    )) {

                throw new IllegalStateException(
                        "Solver result metadata mismatch"
                );
            }

            String status =
                    result.path("status").asText();

            boolean hasSolution =
                    "FEASIBLE".equals(status)
                            || "OPTIMAL".equals(status);

            // 6. 해가 존재하는 경우
            if (hasSolution) {

                if (exitCode != 0) {

                    throw new IllegalStateException(
                            "Unexpected solver exit code"
                    );
                }

                validateResult(
                        result,
                        problemId,
                        totalSurgeries
                );

                // CP-SAT 결과를 기존 C++ 검증기로 교차 검증
                if ("cp-sat".equals(algorithm)) {

                    verifyExactSolution(
                            inputFile,
                            outputFile,
                            workDir,
                            result
                    );
                }

                // Robust SA 전용 결과 검증
                else if ("robust-sa".equals(algorithm)) {

                    validateRobustResult(
                            result,
                            budget
                    );

                    result.put("verified", true);
                }

                else {

                    result.put("verified", true);
                }
            }

            // 7. 해가 없는 CP-SAT 결과
            else {

                if (!"cp-sat".equals(algorithm)
                        || exitCode != 2
                        || (!"UNKNOWN".equals(status)
                        && !"INFEASIBLE".equals(status))) {

                    throw new IllegalStateException(
                            "Unexpected solver status: " + status
                    );
                }

                result.put("verified", false);
            }

            // 백엔드 알고리즘 코드로 정규화
            result.put("algorithm", algorithm);

            result.put("hasSolution", hasSolution);

            return result;

        } catch (IOException exception) {

            throw new IllegalStateException(
                    "Solver file or process error",
                    exception
            );

        } catch (InterruptedException exception) {

            Thread.currentThread().interrupt();

            throw new IllegalStateException(
                    "Solver execution interrupted",
                    exception
            );

        } finally {

            cleanup(workDir);
        }
    }

    // ========================================
    // Robust SA 결과 검증
    // ========================================

    private void validateRobustResult(
            JsonNode result,
            int budget
    ) {

        JsonNode robustObjective =
                result.path("robustObjective");

        JsonNode robustness =
                result.path("robustness");

        JsonNode evaluations =
                result.path("candidateEvaluations");

        JsonNode scenarioEvaluations =
                result.path("scenarioEvaluations");

        JsonNode trace =
                result.path("trace");

        if (!result.path("verified").asBoolean(false)
                || !finiteNumber(robustObjective)
                || !finiteNumber(result.path("objective"))
                || !robustness.isObject()

                || !evaluations.isIntegralNumber()
                || !evaluations.canConvertToInt()
                || evaluations.asInt() < 1
                || evaluations.asInt() > budget

                || !scenarioEvaluations.isIntegralNumber()
                || !scenarioEvaluations.canConvertToLong()

                || !"robust".equals(
                        result.path("traceObjective").asText()
                )

                || !trace.isArray()
                || trace.size() != evaluations.asInt()) {

            throw new IllegalStateException(
                    "Invalid robust solver result"
            );
        }

        // 현재 기본 시나리오 설정 검증
        if (robustness.path("scenarioCount").asInt(-1)
                    != ROBUST_SCENARIOS

                || robustness.path("scenarioSeed").asInt(-1)
                    != ROBUST_SCENARIO_SEED

                || scenarioEvaluations.asLong()
                    != (long) evaluations.asInt() * ROBUST_SCENARIOS) {

            throw new IllegalStateException(
                    "Robust scenario configuration mismatch"
            );
        }

        // 학습용 시나리오 분포 및 위험도 지표 확인
        JsonNode training =
                robustness.path("trainingObjective");

        if (training.path("count").asInt(-1)
                    != ROBUST_SCENARIOS

                || !finiteNumber(training.path("mean"))
                || !finiteNumber(training.path("sampleStdDev"))
                || !finiteNumber(training.path("p95"))

                || !finiteNumber(
                        robustness.path("tailMeanObjective")
                )

                || !finiteNumber(
                        robustness.path("riskAdjustedObjective")
                )

                || !finiteNumber(
                        robustness.path("expectedCancelledSurgeries")
                )

                || !finiteNumber(
                        robustness.path("expectedOvertimeMinutes")
                )

                || !validProbability(
                        robustness.path("anyCancellationProbability")
                )

                || !validProbability(
                        robustness.path(
                                "anyUnassignedEmergencyProbability"
                        )
                )) {

            throw new IllegalStateException(
                    "Invalid robustness metrics"
            );
        }

        // 최종 수렴 기록과 반환된 목적함수가 일치하는지 검사
        JsonNode last =
                trace.get(trace.size() - 1);

        if (!finiteNumber(last.path("bestObjective"))

                || !finiteNumber(
                        last.path("bestNominalObjective")
                )

                || Double.compare(
                        last.path("bestObjective").asDouble(),
                        robustObjective.asDouble()
                ) != 0

                || Double.compare(
                        last.path("bestNominalObjective").asDouble(),
                        result.path("objective").asDouble()
                ) != 0) {

            throw new IllegalStateException(
                    "Robust convergence result mismatch"
            );
        }
    }

    private boolean finiteNumber(JsonNode node) {

        return node.isNumber()
                && Double.isFinite(node.asDouble());
    }

    private boolean validProbability(JsonNode node) {

        return finiteNumber(node)
                && node.asDouble() >= 0.0
                && node.asDouble() <= 1.0;
    }

    // ========================================
    // 프로세스 실행 및 시간 제한
    // ========================================

    private int runProcess(
            List<String> command,
            Path stdoutFile,
            Path stderrFile,
            int timeoutSeconds
    ) throws IOException, InterruptedException {

        ProcessBuilder builder =
                new ProcessBuilder(command);

        builder.directory(projectRoot.toFile());

        builder.redirectOutput(stdoutFile.toFile());

        builder.redirectError(stderrFile.toFile());

        // 솔버 프로세스에 DB 비밀번호를 전달하지 않는다.
        builder.environment().remove(
                "OROPTIMA_DB_PASSWORD"
        );

        builder.environment().remove(
                "SPRING_DATASOURCE_PASSWORD"
        );

        Process process = builder.start();

        try {

            boolean finished =
                    process.waitFor(
                            timeoutSeconds,
                            TimeUnit.SECONDS
                    );

            if (!finished) {

                process.destroyForcibly();

                process.waitFor(
                        5,
                        TimeUnit.SECONDS
                );

                throw new SolverTimeoutException(
                        "Solver execution timed out"
                );
            }

            return process.exitValue();

        } finally {

            if (process.isAlive()) {

                process.destroyForcibly();
            }
        }
    }

    // ========================================
    // CP-SAT 결과 교차 검증
    // ========================================

    private void verifyExactSolution(
            Path inputFile,
            Path outputFile,
            Path workDir,
            ObjectNode result
    ) throws IOException, InterruptedException {

        Path verificationFile =
                workDir.resolve("verification.json");

        Path errorFile =
                workDir.resolve("verification-error.log");

        int exitCode = runProcess(

                List.of(
                        exactVerifier.toString(),

                        inputFile.toString(),

                        outputFile.toString()
                ),

                verificationFile,

                errorFile,

                30
        );

        if (exitCode != 0) {

            throw processFailure(
                    "cp-sat-verification",
                    exitCode,
                    errorFile
            );
        }

        JsonNode verification =
                mapper.readTree(
                        verificationFile.toFile()
                );

        if (verification == null
                || !verification.path("verified")
                        .asBoolean(false)) {

            throw new IllegalStateException(
                    "CP-SAT result verification failed"
            );
        }

        // 기존 C++ 평가 기준으로 성능 지표 통일
        ObjectNode metrics =
                mapper.createObjectNode();

        metrics.set(
                "assignedSurgeries",
                verification.path("assigned")
        );

        metrics.set(
                "unassignedSurgeries",
                verification.path("unassigned")
        );

        metrics.put(
                "totalSurgeries",

                verification.path("assigned").asInt()
                        + verification.path("unassigned").asInt()
        );

        metrics.set(
                "unassignedEmergency",
                verification.path("unassigned_emergency")
        );

        metrics.set(
                "completionPercent",
                verification.path("completion_pct")
        );

        metrics.set(
                "utilizationPercent",
                verification.path("utilization_pct")
        );

        metrics.set(
                "idleMinutes",
                verification.path("idle_min")
        );

        metrics.set(
                "totalOvertimeMinutes",
                verification.path("overtime_resource_min")
        );

        metrics.set(
                "electiveWaitingMinutes",
                verification.path("elective_wait_min")
        );

        metrics.set(
                "emergencyWaitingMinutes",
                verification.path("emergency_wait_min")
        );

        result.set("metrics", metrics);

        result.set("verification", verification);

        result.put("verified", true);
    }

    // ========================================
    // 기본 일정 결과 검증
    // ========================================

    private void validateResult(
            JsonNode result,
            String problemId,
            int totalSurgeries
    ) {

        JsonNode schedule =
                result.path("schedule");

        JsonNode entries =
                schedule.path("entries");

        JsonNode assigned =
                result.path("assigned");

        JsonNode unassigned =
                result.path("unassigned");

        JsonNode unassignedIds =
                result.path("unassignedSurgeryIds");

        if (!entries.isArray()

                || !problemId.equals(
                        schedule.path("instanceId").asText()
                )

                || !result.path("objective").isNumber()

                || !assigned.isIntegralNumber()

                || !unassigned.isIntegralNumber()

                || !unassignedIds.isArray()

                || assigned.asInt() != entries.size()

                || unassigned.asInt() != unassignedIds.size()

                || assigned.asInt() + unassigned.asInt()
                    != totalSurgeries) {

            throw new IllegalStateException(
                    "Invalid schedule result"
            );
        }
    }

    // ========================================
    // 실행 설정 검증
    // ========================================

    private void validateArguments(
            String algorithm,
            int budget,
            int seed,
            int timeLimitSeconds,
            int workers
    ) {

        if (algorithm == null

                || (!CPP_ALGORITHMS.contains(algorithm)
                && !"cp-sat".equals(algorithm))) {

            throw new IllegalArgumentException(
                    "Unsupported algorithm"
            );
        }

        if (budget < 1 || budget > 100000) {

            throw new IllegalArgumentException(
                    "Budget must be between 1 and 100000"
            );
        }

        if (seed < 0) {

            throw new IllegalArgumentException(
                    "Seed must be nonnegative"
            );
        }

        if (timeLimitSeconds < 1
                || timeLimitSeconds > 300) {

            throw new IllegalArgumentException(
                    "Invalid time limit"
            );
        }

        if (workers < 1 || workers > 8) {

            throw new IllegalArgumentException(
                    "Invalid worker count"
            );
        }
    }

    // ========================================
    // 프로세스 오류 처리
    // ========================================

    private IllegalStateException processFailure(
            String algorithm,
            int exitCode,
            Path errorFile
    ) throws IOException {

        String message;

        try (
                InputStream stream =
                        Files.newInputStream(errorFile)
        ) {

            message = new String(
                    stream.readNBytes(8192),

                    StandardCharsets.UTF_8
            );
        }

        return new IllegalStateException(
                algorithm
                + " failed with exit code "
                + exitCode
                + ": "
                + message
        );
    }

    // ========================================
    // 임시 디렉토리 정리
    // ========================================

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

            System.err.println(
                    "[WARN] Temporary solver directory "
                    + "cleanup failed: "
                    + workDir
            );
        }
    }
}