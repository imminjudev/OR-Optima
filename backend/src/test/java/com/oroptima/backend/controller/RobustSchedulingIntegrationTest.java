package com.oroptima.backend.controller;

import com.fasterxml.jackson.databind.JsonNode;
import com.fasterxml.jackson.databind.ObjectMapper;
import com.fasterxml.jackson.databind.node.ObjectNode;

import com.oroptima.backend.repository.ProblemDatasetRepository;
import com.oroptima.backend.repository.SchedulingExperimentRepository;

import org.junit.jupiter.api.Test;

import org.springframework.beans.factory.annotation.Autowired;
import org.springframework.beans.factory.annotation.Value;

import org.springframework.boot.test.context.SpringBootTest;
import org.springframework.boot.test.autoconfigure.web.servlet.AutoConfigureMockMvc;

import org.springframework.http.MediaType;

import org.springframework.test.context.ActiveProfiles;
import org.springframework.test.web.servlet.MockMvc;

import java.nio.file.Files;
import java.nio.file.Path;

import java.util.UUID;
import java.util.concurrent.TimeUnit;

import static org.assertj.core.api.Assertions.assertThat;

import static org.springframework.test.web.servlet.request.MockMvcRequestBuilders.*;

import static org.springframework.test.web.servlet.result.MockMvcResultMatchers.*;

@SpringBootTest
@AutoConfigureMockMvc
@ActiveProfiles("test")
class RobustSchedulingIntegrationTest {

    @Autowired
    private MockMvc mockMvc;

    @Autowired
    private ObjectMapper mapper;

    @Autowired
    private SchedulingExperimentRepository experimentRepository;

    @Autowired
    private ProblemDatasetRepository datasetRepository;

    @Value("${oroptima.solver.project-root}")
    private String projectRoot;

    // 테스트 요청 생성
    private ObjectNode createRequest() throws Exception {

        Path path = Path.of(projectRoot)
                .resolve("data/synthetic/small_10.json");

        ObjectNode document =
                (ObjectNode) mapper.readTree(
                        Files.readString(path)
                );

        ObjectNode problem =
                (ObjectNode) document.path("problem");

        problem.put(
                "id",

                "ROBUST-BACKEND-" + UUID.randomUUID()
        );

        ObjectNode request =
                mapper.createObjectNode();

        request.put("algorithm", "robust-sa");

        // 통합 테스트이므로 작은 탐색 예산 사용
        request.put("budget", 3);

        request.put("seed", 42);

        request.set(
                "problemDocument",
                document
        );

        return request;
    }

    // Test 01: 동기식 Robust SA 실행
    @Test
    void solveRobustSynchronously() throws Exception {

        mockMvc.perform(

                        post("/api/scheduling/solve")

                                .contentType(
                                        MediaType.APPLICATION_JSON
                                )

                                .content(
                                        createRequest().toString()
                                )
                )

                .andExpect(
                        status().isOk()
                )

                .andExpect(
                        jsonPath("$.algorithm")
                                .value("robust-sa")
                )

                .andExpect(
                        jsonPath("$.status")
                                .value("FEASIBLE")
                )

                .andExpect(
                        jsonPath("$.verified")
                                .value(true)
                )

                .andExpect(
                        jsonPath("$.hasSolution")
                                .value(true)
                )

                .andExpect(
                        jsonPath("$.objective")
                                .isNumber()
                )

                .andExpect(
                        jsonPath("$.robustObjective")
                                .isNumber()
                )

                .andExpect(
                        jsonPath("$.candidateEvaluations")
                                .value(3)
                )

                .andExpect(
                        jsonPath("$.scenarioEvaluations")
                                .value(96)
                )

                .andExpect(
                        jsonPath("$.robustness.scenarioCount")
                                .value(32)
                )

                .andExpect(
                        jsonPath("$.robustness.scenarioSeed")
                                .value(4242)
                )

                .andExpect(
                        jsonPath("$.robustness.tailMeanObjective")
                                .isNumber()
                )

                .andExpect(
                        jsonPath("$.traceObjective")
                                .value("robust")
                )

                .andExpect(
                        jsonPath("$.trace")
                                .isArray()
                );
    }

    // Test 02: 비동기 작업 및 실험 이력 저장
    @Test
    void submitRobustJobAndReadHistory() throws Exception {

        String response = mockMvc.perform(

                        post("/api/scheduling/jobs")

                                .contentType(
                                        MediaType.APPLICATION_JSON
                                )

                                .content(
                                        createRequest().toString()
                                )
                )

                .andExpect(
                        status().isAccepted()
                )

                .andExpect(
                        header().exists("Location")
                )

                .andExpect(
                        jsonPath("$.status")
                                .value("PENDING")
                )

                .andReturn()

                .getResponse()

                .getContentAsString();

        JsonNode submitted =
                mapper.readTree(response);

        long jobId =
                submitted.path("jobId").asLong();

        long datasetId =
                submitted.path("datasetId").asLong();

        JsonNode completed = null;

        try {

            completed = awaitCompletion(jobId);

            assertThat(
                    completed.path("status").asText()
            ).isEqualTo("COMPLETED");

            assertThat(
                    completed.path("algorithm").asText()
            ).isEqualTo("robust-sa");

            JsonNode result =
                    completed.path("result");

            assertThat(
                    result.path("verified").asBoolean()
            ).isTrue();

            assertThat(
                    result.path("robustObjective").isNumber()
            ).isTrue();

            assertThat(
                    result.path("scenarioEvaluations").asInt()
            ).isEqualTo(96);

            assertThat(
                    completed.path("objectiveValue").asDouble()
            ).isEqualTo(
                    result.path("objective").asDouble()
            );

            // 실험 상세 데이터 검증
            mockMvc.perform(

                            get(
                                    "/api/experiments/{id}",
                                    jobId
                            )
                    )

                    .andExpect(
                            status().isOk()
                    )

                    .andExpect(
                            jsonPath("$.experiment.algorithm")
                                    .value("robust-sa")
                    )

                    .andExpect(
                            jsonPath("$.result.robustObjective")
                                    .isNumber()
                    )

                    .andExpect(
                            jsonPath(
                                    "$.result.robustness.scenarioCount"
                            ).value(32)
                    );

            // robust-sa 필터 조회 검증
            mockMvc.perform(

                            get("/api/experiments")

                                    .param(
                                            "algorithm",
                                            "robust-sa"
                                    )

                                    .param(
                                            "datasetId",
                                            String.valueOf(datasetId)
                                    )
                    )

                    .andExpect(
                            status().isOk()
                    )

                    .andExpect(
                            jsonPath("$.totalElements")
                                    .value(1)
                    )

                    .andExpect(
                            jsonPath("$.items[0].algorithm")
                                    .value("robust-sa")
                    );

        } finally {

            // 이 테스트에서 생성한 완료 작업만 정리한다.
            if (completed != null) {

                String status =
                        completed.path("status").asText();

                if ("COMPLETED".equals(status)
                        || "FAILED".equals(status)) {

                    experimentRepository.deleteById(jobId);

                    datasetRepository.deleteById(datasetId);
                }
            }
        }
    }

    // Test 03: 잘못된 탐색 예산
    @Test
    void rejectInvalidRobustBudget() throws Exception {

        ObjectNode request = createRequest();

        request.put("budget", 0);

        mockMvc.perform(

                        post("/api/scheduling/solve")

                                .contentType(
                                        MediaType.APPLICATION_JSON
                                )

                                .content(
                                        request.toString()
                                )
                )

                .andExpect(
                        status().isBadRequest()
                );
    }

    // 비동기 작업 완료 대기
    private JsonNode awaitCompletion(
            long jobId
    ) throws Exception {

        long deadline =
                System.nanoTime()
                        + TimeUnit.SECONDS.toNanos(60);

        while (System.nanoTime() < deadline) {

            String response = mockMvc.perform(

                            get(
                                    "/api/scheduling/jobs/{jobId}",
                                    jobId
                            )
                    )

                    .andExpect(
                            status().isOk()
                    )

                    .andReturn()

                    .getResponse()

                    .getContentAsString();

            JsonNode job =
                    mapper.readTree(response);

            String status =
                    job.path("status").asText();

            if ("COMPLETED".equals(status)
                    || "FAILED".equals(status)) {

                return job;
            }

            Thread.sleep(100);
        }

        throw new AssertionError(
                "Robust job did not finish within 60 seconds: "
                        + jobId
        );
    }
}