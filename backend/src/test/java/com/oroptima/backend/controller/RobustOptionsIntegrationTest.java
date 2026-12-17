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
class RobustOptionsIntegrationTest {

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

    private ObjectNode createRequest() throws Exception {

        Path path = Path.of(projectRoot)
                .resolve("data/synthetic/small_10.json");

        ObjectNode document = (ObjectNode) mapper.readTree(
                Files.readString(path)
        );

        ObjectNode problem =
                (ObjectNode) document.path("problem");

        problem.put(
                "id",
                "ROBUST-OPTIONS-" + UUID.randomUUID()
        );

        ObjectNode request = mapper.createObjectNode();

        request.put("algorithm", "robust-sa");

        request.put("budget", 3);

        request.put("seed", 42);

        request.set("problemDocument", document);

        ObjectNode options =
                request.putObject("robustOptions");

        options.put("scenarioCount", 4);

        options.put("scenarioSeed", 4294967295L);

        options.put("robustnessWeight", 0.7);

        options.put("tailWeight", 0.4);

        options.put("tailFraction", 0.25);

        options.put("generalSurgeryCv", 0.15);

        options.put("orthopedicsCv", 0.25);

        options.put("cardiacSurgeryCv", 0.35);

        return request;
    }

    // Test 01: 사용자 지정 설정으로 동기식 실행
    @Test
    void solveWithCustomOptions() throws Exception {

        mockMvc.perform(
                        post("/api/scheduling/solve")
                                .contentType(MediaType.APPLICATION_JSON)
                                .content(createRequest().toString())
                )

                .andExpect(status().isOk())

                .andExpect(
                        jsonPath("$.algorithm").value("robust-sa")
                )

                .andExpect(
                        jsonPath("$.verified").value(true)
                )

                .andExpect(
                        jsonPath("$.robustness.scenarioCount").value(4)
                )

                .andExpect(
                        jsonPath("$.robustness.scenarioSeed")
                                .value(4294967295L)
                )

                .andExpect(
                        jsonPath("$.robustness.robustnessWeight")
                                .value(0.7)
                )

                .andExpect(
                        jsonPath("$.robustness.tailWeight")
                                .value(0.4)
                )

                .andExpect(
                        jsonPath("$.robustness.tailFraction")
                                .value(0.25)
                )

                .andExpect(
                        jsonPath("$.robustness.uncertainty.generalSurgeryCv")
                                .value(0.15)
                )

                .andExpect(
                        jsonPath("$.robustness.uncertainty.orthopedicsCv")
                                .value(0.25)
                )

                .andExpect(
                        jsonPath("$.robustness.uncertainty.cardiacSurgeryCv")
                                .value(0.35)
                )

                .andExpect(
                        jsonPath("$.candidateEvaluations").value(3)
                )

                .andExpect(
                        jsonPath("$.scenarioEvaluations").value(12)
                );
    }

    // Test 02: 시나리오가 한 개일 때 표준편차 처리
    @Test
    void acceptSingleScenario() throws Exception {

        ObjectNode request = createRequest();

        ((ObjectNode) request.path("robustOptions"))
                .put("scenarioCount", 1);

        String response = mockMvc.perform(

                        post("/api/scheduling/solve")
                                .contentType(MediaType.APPLICATION_JSON)
                                .content(request.toString())
                )

                .andExpect(status().isOk())

                .andExpect(
                        jsonPath("$.verified").value(true)
                )

                .andExpect(
                        jsonPath("$.scenarioEvaluations").value(3)
                )

                .andReturn()
                .getResponse()
                .getContentAsString();

        JsonNode result = mapper.readTree(response);

        assertThat(
                result.path("robustness")
                        .path("trainingObjective")
                        .path("sampleStdDev")
                        .isNull()
        ).isTrue();
    }

    // Test 03: 음수 변동계수 거부
    @Test
    void rejectNegativeCv() throws Exception {

        ObjectNode request = createRequest();

        ((ObjectNode) request.path("robustOptions"))
                .put("generalSurgeryCv", -0.1);

        assertBadRequest(request);
    }

    // Test 04: 잘못된 꼬리 비율 거부
    @Test
    void rejectInvalidTailFraction() throws Exception {

        ObjectNode request = createRequest();

        ((ObjectNode) request.path("robustOptions"))
                .put("tailFraction", 0.0);

        assertBadRequest(request);
    }

    // Test 05: 시나리오 개수 초과 거부
    @Test
    void rejectTooManyScenarios() throws Exception {

        ObjectNode request = createRequest();

        ((ObjectNode) request.path("robustOptions"))
                .put("scenarioCount", 4097);

        assertBadRequest(request);
    }

    // Test 06: 시나리오 시드 범위 초과 거부
    @Test
    void rejectInvalidScenarioSeed() throws Exception {

        ObjectNode request = createRequest();

        ((ObjectNode) request.path("robustOptions"))
                .put("scenarioSeed", 4294967296L);

        assertBadRequest(request);
    }

    // Test 07: 일반 SA에서 Robust 설정 사용 거부
    @Test
    void rejectOptionsForNonRobustAlgorithm() throws Exception {

        ObjectNode request = createRequest();

        request.put("algorithm", "sa");

        assertBadRequest(request);
    }

    // Test 08: 과도한 연산량 거부
    @Test
    void rejectExcessiveEvaluationBudget() throws Exception {

        ObjectNode request = createRequest();

        request.put("budget", 100000);

        ((ObjectNode) request.path("robustOptions"))
                .put("scenarioCount", 32);

        assertBadRequest(request);
    }

    // Test 09: 비동기 작업 및 MySQL 설정 저장
    @Test
    void persistCustomOptionsWithAsyncJob() throws Exception {

        String response = mockMvc.perform(

                        post("/api/scheduling/jobs")

                                .contentType(MediaType.APPLICATION_JSON)

                                .content(createRequest().toString())
                )

                .andExpect(status().isAccepted())

                .andReturn()
                .getResponse()
                .getContentAsString();

        JsonNode submitted = mapper.readTree(response);

        long jobId = submitted.path("jobId").asLong();

        long datasetId = submitted.path("datasetId").asLong();

        JsonNode completed = null;

        try {

            completed = awaitCompletion(jobId);

            assertThat(
                    completed.path("status").asText()
            ).isEqualTo("COMPLETED");

            assertThat(
                    completed.path("result")
                            .path("scenarioEvaluations")
                            .asInt()
            ).isEqualTo(12);

            mockMvc.perform(

                            get("/api/experiments/{id}", jobId)
                    )

                    .andExpect(status().isOk())

                    .andExpect(
                            jsonPath("$.experiment.algorithm")
                                    .value("robust-sa")
                    )

                    .andExpect(
                            jsonPath("$.parameters.robustOptions.scenarioCount")
                                    .value(4)
                    )

                    .andExpect(
                            jsonPath("$.parameters.robustOptions.scenarioSeed")
                                    .value(4294967295L)
                    )

                    .andExpect(
                            jsonPath("$.parameters.robustOptions.robustnessWeight")
                                    .value(0.7)
                    )

                    .andExpect(
                            jsonPath("$.parameters.robustOptions.tailWeight")
                                    .value(0.4)
                    )

                    .andExpect(
                            jsonPath("$.parameters.robustOptions.tailFraction")
                                    .value(0.25)
                    )

                    .andExpect(
                            jsonPath("$.parameters.robustOptions.generalSurgeryCv")
                                    .value(0.15)
                    )

                    .andExpect(
                            jsonPath("$.parameters.robustOptions.orthopedicsCv")
                                    .value(0.25)
                    )

                    .andExpect(
                            jsonPath("$.parameters.robustOptions.cardiacSurgeryCv")
                                    .value(0.35)
                    )

                    .andExpect(
                            jsonPath("$.result.verified")
                                    .value(true)
                    )

                    .andExpect(
                            jsonPath("$.result.robustness.scenarioCount")
                                    .value(4)
                    )

                    .andExpect(
                            jsonPath("$.result.robustObjective")
                                    .isNumber()
                    );

        } finally {

            if (completed != null) {

                String state = completed.path("status").asText();

                if ("COMPLETED".equals(state)
                        || "FAILED".equals(state)) {

                    experimentRepository.deleteById(jobId);

                    datasetRepository.deleteById(datasetId);
                }
            }
        }
    }

    private void assertBadRequest(
            ObjectNode request
    ) throws Exception {

        mockMvc.perform(

                        post("/api/scheduling/solve")

                                .contentType(MediaType.APPLICATION_JSON)

                                .content(request.toString())
                )

                .andExpect(status().isBadRequest());
    }

    private JsonNode awaitCompletion(
            long jobId
    ) throws Exception {

        long deadline =
                System.nanoTime()
                        + TimeUnit.SECONDS.toNanos(60);

        while (System.nanoTime() < deadline) {

            String response = mockMvc.perform(

                            get("/api/scheduling/jobs/{jobId}", jobId)
                    )

                    .andExpect(status().isOk())

                    .andReturn()
                    .getResponse()
                    .getContentAsString();

            JsonNode job = mapper.readTree(response);

            String state = job.path("status").asText();

            if ("COMPLETED".equals(state)
                    || "FAILED".equals(state)) {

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