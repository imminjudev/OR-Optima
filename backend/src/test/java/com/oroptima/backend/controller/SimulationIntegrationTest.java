package com.oroptima.backend.controller;

import com.fasterxml.jackson.databind.JsonNode;
import com.fasterxml.jackson.databind.ObjectMapper;
import com.fasterxml.jackson.databind.node.ObjectNode;

import com.oroptima.backend.dto.JobResponse;
import com.oroptima.backend.dto.SolveRequest;

import com.oroptima.backend.repository.ProblemDatasetRepository;
import com.oroptima.backend.repository.SchedulingExperimentRepository;
import com.oroptima.backend.repository.SimulationEvaluationRepository;

import com.oroptima.backend.service.JobPersistenceService;
import com.oroptima.backend.service.SchedulingService;

import org.junit.jupiter.api.AfterEach;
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

import static org.assertj.core.api.Assertions.assertThat;

import static org.springframework.test.web.servlet.request.MockMvcRequestBuilders.*;

import static org.springframework.test.web.servlet.result.MockMvcResultMatchers.*;

@SpringBootTest
@AutoConfigureMockMvc
@ActiveProfiles("test")
class SimulationIntegrationTest {

    @Autowired
    private MockMvc mockMvc;

    @Autowired
    private ObjectMapper mapper;

    @Autowired
    private SchedulingService schedulingService;

    @Autowired
    private JobPersistenceService jobPersistenceService;

    @Autowired
    private SimulationEvaluationRepository simulationRepository;

    @Autowired
    private SchedulingExperimentRepository experimentRepository;

    @Autowired
    private ProblemDatasetRepository datasetRepository;

    @Value("${oroptima.solver.project-root}")
    private String projectRoot;

    private Long experimentId;

    private Long datasetId;

    private void createSource(
            String algorithm,
            boolean complete
    ) throws Exception {

        Path path = Path.of(projectRoot)
                .resolve("data/synthetic/small_10.json");

        ObjectNode document =
                (ObjectNode) mapper.readTree(
                        Files.readString(path)
                );

        ((ObjectNode) document.path("problem"))

                .put(
                        "id",
                        "SIMULATION-BACKEND-" + UUID.randomUUID()
                );

        SolveRequest request = new SolveRequest(

                algorithm,

                3,

                42,

                30,

                1,

                document
        );

        JobResponse job =
                jobPersistenceService.create(request);

        this.experimentId = job.jobId();

        this.datasetId = job.datasetId();

        if (complete) {

            jobPersistenceService.markRunning(experimentId);

            ObjectNode result =
                    schedulingService.solve(request);

            jobPersistenceService.complete(
                    experimentId,
                    result
            );
        }
    }

    private ObjectNode simulationRequest() {

        ObjectNode request = mapper.createObjectNode();

        request.put("trials", 16);

        request.put("seed", 987654321L);

        request.put("generalSurgeryCv", 0.2);

        request.put("orthopedicsCv", 0.25);

        request.put("cardiacSurgeryCv", 0.35);

        return request;
    }

    // Test 01: 실행, 저장, 상세 조회, 목록 조회 및 재현성
    @Test
    void evaluateAndPersistSimulation() throws Exception {

        createSource("robust-sa", true);

        ObjectNode request = simulationRequest();

        String response = mockMvc.perform(

                        post(
                                "/api/experiments/{id}/simulations",
                                experimentId
                        )

                                .contentType(
                                        MediaType.APPLICATION_JSON
                                )

                                .content(request.toString())
                )

                .andExpect(status().isCreated())

                .andExpect(header().exists("Location"))

                .andExpect(
                        jsonPath("$.result.simulationType")
                                .value("monte-carlo")
                )

                .andExpect(
                        jsonPath("$.result.verified")
                                .value(true)
                )

                .andExpect(
                        jsonPath("$.result.completedTrials")
                                .value(16)
                )

                .andExpect(
                        jsonPath("$.result.config.seed")
                                .value(987654321L)
                )

                .andExpect(
                        jsonPath("$.result.summary.objective.mean")
                                .isNumber()
                )

                .andExpect(
                        jsonPath("$.result.summary.objective.p95")
                                .isNumber()
                )

                .andExpect(
                        jsonPath("$.result.risk.anyCancellationProbability")
                                .isNumber()
                )

                .andReturn()
                .getResponse()
                .getContentAsString();

        JsonNode first =
                mapper.readTree(response);

        long simulationId =
                first.path("simulationId").asLong();

        mockMvc.perform(

                        get(
                                "/api/simulations/{id}",
                                simulationId
                        )
                )

                .andExpect(status().isOk())

                .andExpect(
                        jsonPath("$.result.completedTrials")
                                .value(16)
                )

                .andExpect(
                        jsonPath("$.result.algorithm")
                                .value("robust-sa")
                );

        String secondResponse = mockMvc.perform(

                        post(
                                "/api/experiments/{id}/simulations",
                                experimentId
                        )

                                .contentType(
                                        MediaType.APPLICATION_JSON
                                )

                                .content(request.toString())
                )

                .andExpect(status().isCreated())

                .andReturn()
                .getResponse()
                .getContentAsString();

        JsonNode second =
                mapper.readTree(secondResponse);

        // 같은 문제, 일정, 설정, 시드는 같은 시행 결과를 만들어야 한다.
        assertThat(
                second.path("result").path("trials")
        ).isEqualTo(
                first.path("result").path("trials")
        );

        mockMvc.perform(

                        get(
                                "/api/experiments/{id}/simulations",
                                experimentId
                        )
                )

                .andExpect(status().isOk())

                .andExpect(
                        jsonPath("$.totalElements")
                                .value(2)
                )

                .andExpect(
                        jsonPath("$.items[0].meanObjective")
                                .isNumber()
                )

                .andExpect(
                        jsonPath("$.items[0].resultJson")
                                .doesNotExist()
                );

        assertThat(
                simulationRepository.existsById(simulationId)
        ).isTrue();
    }

    // Test 02: 단일 시행의 표본 표준편차
    @Test
    void handleSingleTrial() throws Exception {

        createSource("fifo", true);

        ObjectNode request = simulationRequest();

        request.put("trials", 1);

        String response = mockMvc.perform(

                        post(
                                "/api/experiments/{id}/simulations",
                                experimentId
                        )

                                .contentType(
                                        MediaType.APPLICATION_JSON
                                )

                                .content(request.toString())
                )

                .andExpect(status().isCreated())

                .andReturn()
                .getResponse()
                .getContentAsString();

        JsonNode result =
                mapper.readTree(response).path("result");

        assertThat(

                result.path("summary")
                        .path("objective")
                        .path("sampleStdDev")
                        .isNull()

        ).isTrue();
    }

    // Test 03: 잘못된 시행 횟수 거부
    @Test
    void rejectInvalidTrials() throws Exception {

        ObjectNode request = simulationRequest();

        request.put("trials", 0);

        mockMvc.perform(

                        post(
                                "/api/experiments/{id}/simulations",
                                Long.MAX_VALUE
                        )

                                .contentType(
                                        MediaType.APPLICATION_JSON
                                )

                                .content(request.toString())
                )

                .andExpect(status().isBadRequest());
    }

    // Test 04: 존재하지 않는 실험 거부
    @Test
    void rejectMissingExperiment() throws Exception {

        mockMvc.perform(

                        post(
                                "/api/experiments/{id}/simulations",
                                Long.MAX_VALUE
                        )

                                .contentType(
                                        MediaType.APPLICATION_JSON
                                )

                                .content(
                                        simulationRequest().toString()
                                )
                )

                .andExpect(status().isNotFound());
    }

    // Test 05: 완료되지 않은 작업 평가 거부
    @Test
    void rejectPendingExperiment() throws Exception {

        createSource("sa", false);

        mockMvc.perform(

                        post(
                                "/api/experiments/{id}/simulations",
                                experimentId
                        )

                                .contentType(
                                        MediaType.APPLICATION_JSON
                                )

                                .content(
                                        simulationRequest().toString()
                                )
                )

                .andExpect(status().isConflict());
    }

    // Test 06: Robust SA 학습 시드 재사용 거부
    @Test
    void rejectRobustTrainingSeed() throws Exception {

        createSource("robust-sa", true);

        ObjectNode request =
                simulationRequest();

        request.put("seed", 4242L);

        mockMvc.perform(

                        post(
                                "/api/experiments/{id}/simulations",
                                experimentId
                        )

                                .contentType(
                                        MediaType.APPLICATION_JSON
                                )

                                .content(request.toString())
                )

                .andExpect(status().isBadRequest());
    }

    @AfterEach
    void cleanup() {

        if (experimentId != null) {

            simulationRepository.deleteByExperiment_Id(
                    experimentId
            );

            experimentRepository.deleteById(
                    experimentId
            );
        }

        if (datasetId != null) {

            datasetRepository.deleteById(
                    datasetId
            );
        }
    }
}