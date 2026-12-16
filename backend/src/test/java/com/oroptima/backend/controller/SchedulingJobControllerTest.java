package com.oroptima.backend.controller;

import com.fasterxml.jackson.databind.JsonNode;
import com.fasterxml.jackson.databind.ObjectMapper;
import com.fasterxml.jackson.databind.node.ObjectNode;

import com.oroptima.backend.repository.ProblemDatasetRepository;
import com.oroptima.backend.repository.SchedulingExperimentRepository;

import org.junit.jupiter.api.Test;
import org.junit.jupiter.params.ParameterizedTest;
import org.junit.jupiter.params.provider.ValueSource;

import org.springframework.beans.factory.annotation.Autowired;
import org.springframework.beans.factory.annotation.Value;

import org.springframework.boot.test.context.SpringBootTest;
import org.springframework.boot.test.autoconfigure.web.servlet.AutoConfigureMockMvc;

import org.springframework.http.MediaType;

import org.springframework.test.context.ActiveProfiles;
import org.springframework.test.web.servlet.MockMvc;

import java.nio.file.Files;
import java.nio.file.Path;

import java.util.concurrent.TimeUnit;

import static org.assertj.core.api.Assertions.assertThat;

import static org.springframework.test.web.servlet.request.MockMvcRequestBuilders.*;

import static org.springframework.test.web.servlet.result.MockMvcResultMatchers.*;

@SpringBootTest
@AutoConfigureMockMvc
@ActiveProfiles("test")
class SchedulingJobControllerTest {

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

    private ObjectNode createRequest(
            String algorithm
    ) throws Exception {

        Path path = Path.of(projectRoot)
                .resolve("data/synthetic/small_10.json");

        ObjectNode request =
                mapper.createObjectNode();

        request.put("algorithm", algorithm);

        request.put("budget", 100);

        request.put("seed", 42);

        request.set(

                "problemDocument",

                mapper.readTree(
                        Files.readString(path)
                )
        );

        return request;
    }

    // Test 01~02: FIFO와 SA 비동기 실행
    @ParameterizedTest
    @ValueSource(strings = {"fifo", "sa"})
    void submitAndCompleteJob(
            String algorithm
    ) throws Exception {

        String response = mockMvc.perform(

                        post("/api/scheduling/jobs")

                                .contentType(
                                        MediaType.APPLICATION_JSON
                                )

                                .content(
                                        mapper.writeValueAsString(
                                                createRequest(algorithm)
                                        )
                                )
                )

                .andExpect(status().isAccepted())

                .andExpect(
                        header().exists("Location")
                )

                .andExpect(
                        jsonPath("$.status")
                                .value("PENDING")
                )

                .andExpect(
                        jsonPath("$.jobId")
                                .isNumber()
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
            ).isEqualTo(algorithm);

            assertThat(
                    completed.path("result")
                            .path("verified")
                            .asBoolean()
            ).isTrue();

            assertThat(
                    completed.path("result")
                            .path("schedule")
                            .path("entries")
                            .isArray()
            ).isTrue();

            assertThat(
                    completed.path("objectiveValue")
                            .isNumber()
            ).isTrue();

            assertThat(
                    completed.path("startedAt").isTextual()
            ).isTrue();

            assertThat(
                    completed.path("completedAt").isTextual()
            ).isTrue();

        } finally {

            // 해당 테스트에서 생성한 완료 작업만 정리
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

    // Test 03: 지원하지 않는 알고리즘
    @Test
    void rejectInvalidJob() throws Exception {

        mockMvc.perform(

                        post("/api/scheduling/jobs")

                                .contentType(
                                        MediaType.APPLICATION_JSON
                                )

                                .content(
                                        mapper.writeValueAsString(
                                                createRequest("invalid")
                                        )
                                )
                )

                .andExpect(
                        status().isBadRequest()
                );
    }

    // Test 04: 존재하지 않는 작업 조회
    @Test
    void missingJob() throws Exception {

        mockMvc.perform(

                        get(
                                "/api/scheduling/jobs/{jobId}",

                                Long.MAX_VALUE
                        )
                )

                .andExpect(
                        status().isNotFound()
                );
    }

    private JsonNode awaitCompletion(
            long jobId
    ) throws Exception {

        long deadline = System.nanoTime()
                + TimeUnit.SECONDS.toNanos(30);

        while (System.nanoTime() < deadline) {

            String response = mockMvc.perform(

                            get(
                                    "/api/scheduling/jobs/{jobId}",

                                    jobId
                            )
                    )

                    .andExpect(status().isOk())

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

                "Job did not finish within 30 seconds: "
                        + jobId
        );
    }
}