package com.oroptima.backend.controller;

import com.fasterxml.jackson.databind.ObjectMapper;
import com.fasterxml.jackson.databind.node.ObjectNode;

import com.oroptima.backend.entity.ProblemDataset;
import com.oroptima.backend.entity.SchedulingExperiment;

import com.oroptima.backend.repository.ProblemDatasetRepository;
import com.oroptima.backend.repository.SchedulingExperimentRepository;

import org.junit.jupiter.api.BeforeEach;
import org.junit.jupiter.api.Test;

import org.springframework.beans.factory.annotation.Autowired;
import org.springframework.beans.factory.annotation.Value;

import org.springframework.boot.test.context.SpringBootTest;
import org.springframework.boot.test.autoconfigure.web.servlet.AutoConfigureMockMvc;

import org.springframework.http.MediaType;

import org.springframework.test.context.ActiveProfiles;
import org.springframework.test.web.servlet.MockMvc;
import org.springframework.test.web.servlet.ResultActions;

import org.springframework.transaction.annotation.Transactional;

import java.math.BigDecimal;

import java.nio.file.Files;
import java.nio.file.Path;

import java.util.Map;
import java.util.List;
import java.util.UUID;

import static org.hamcrest.Matchers.*;

import static org.springframework.test.web.servlet.request.MockMvcRequestBuilders.*;

import static org.springframework.test.web.servlet.result.MockMvcResultMatchers.*;

@SpringBootTest
@AutoConfigureMockMvc
@ActiveProfiles("test")
@Transactional
class HistoryControllerTest {

    @Autowired
    private MockMvc mockMvc;

    @Autowired
    private ObjectMapper mapper;

    @Autowired
    private ProblemDatasetRepository datasetRepository;

    @Autowired
    private SchedulingExperimentRepository experimentRepository;

    @Value("${oroptima.solver.project-root}")
    private String projectRoot;

    private String problemId;

    private ProblemDataset firstDataset;

    private SchedulingExperiment sa;

    private SchedulingExperiment exact;

    private SchedulingExperiment different;

    private SchedulingExperiment pending;

    private SchedulingExperiment unknown;

    @BeforeEach
    void prepareData() throws Exception {

        problemId = "HISTORY-TEST-"
                + UUID.randomUUID();

        Path path = Path.of(projectRoot)
                .resolve(
                        "data/synthetic/small_10.json"
                );

        ObjectNode document = (ObjectNode)
                mapper.readTree(
                        Files.readString(path)
                );

        ((ObjectNode) document.path("problem"))
                .put("id", problemId);

        // 실제 내용은 동일하지만 DB ID는 다른 데이터셋
        firstDataset = datasetRepository.saveAndFlush(

                new ProblemDataset(

                        problemId,

                        document.toString()
                )
        );

        ProblemDataset secondDataset =
                datasetRepository.saveAndFlush(

                        new ProblemDataset(

                                problemId,

                                document.toString()
                        )
                );

        // 문제 ID는 같지만 가중치가 다른 데이터셋
        ObjectNode changed = document.deepCopy();

        ObjectNode weights = (ObjectNode)
                changed.path("problem")
                        .path("weights");

        weights.put("idle", 2);

        ProblemDataset changedDataset =
                datasetRepository.saveAndFlush(

                        new ProblemDataset(

                                problemId,

                                changed.toString()
                        )
                );

        // 아래 값들은 조회 및 비교 로직 테스트용 가상 결과
        sa = completed(

                firstDataset,

                "sa",

                new BigDecimal("100"),

                "FEASIBLE",

                false
        );

        exact = completed(

                secondDataset,

                "cp-sat",

                new BigDecimal("80"),

                "OPTIMAL",

                true
        );

        different = completed(

                changedDataset,

                "ga",

                new BigDecimal("90"),

                "FEASIBLE",

                false
        );

        pending = experimentRepository.saveAndFlush(

                new SchedulingExperiment(

                        firstDataset,

                        "fifo",

                        42L,

                        "{}"
                )
        );

        unknown = completed(

                firstDataset,

                "cp-sat",

                null,

                "UNKNOWN",

                false
        );
    }

    private SchedulingExperiment completed(

            ProblemDataset dataset,

            String algorithm,

            BigDecimal objective,

            String status,

            boolean optimal
    ) {

        SchedulingExperiment experiment =
                new SchedulingExperiment(

                        dataset,

                        algorithm,

                        42L,

                        "{\"budget\":200}"
                );

        ObjectNode result =
                mapper.createObjectNode();

        result.put("status", status);

        result.put(
                "hasSolution",
                objective != null
        );

        result.put(
                "verified",
                objective != null
        );

        result.put(
                "provenOptimal",
                optimal
        );

        if (objective != null) {

            result.put(
                    "objective",
                    objective
            );

        } else {

            result.putNull("objective");
        }

        result.putObject("metrics")
                .put("utilizationPercent", 80.0);

        experiment.markRunning();

        experiment.complete(

                objective,

                12.5,

                result.toString()
        );

        return experimentRepository.saveAndFlush(
                experiment
        );
    }

    private ResultActions compare(
            Long... ids
    ) throws Exception {

        return mockMvc.perform(

                post("/api/experiments/compare")

                        .contentType(
                                MediaType.APPLICATION_JSON
                        )

                        .content(
                                mapper.writeValueAsString(

                                        Map.of(
                                                "jobIds",
                                                List.of(ids)
                                        )
                                )
                        )
        );
    }

    // Test 01: 데이터셋 목록 및 페이지 조회
    @Test
    void datasetList() throws Exception {

        mockMvc.perform(

                        get("/api/datasets")

                                .param("problemId", problemId)

                                .param("page", "0")

                                .param("size", "2")
                )

                .andExpect(status().isOk())

                .andExpect(
                        jsonPath("$.totalElements")
                                .value(3)
                )

                .andExpect(
                        jsonPath("$.totalPages")
                                .value(2)
                )

                .andExpect(
                        jsonPath("$.items", hasSize(2))
                );
    }

    // Test 02: 데이터셋 상세 조회
    @Test
    void datasetDetail() throws Exception {

        mockMvc.perform(

                        get(
                                "/api/datasets/{id}",

                                firstDataset.getId()
                        )
                )

                .andExpect(status().isOk())

                .andExpect(

                        jsonPath(
                                "$.problemDocument.problem.id"
                        ).value(problemId)
                );
    }

    // Test 03: 실험 조건별 검색
    @Test
    void filteredExperiments() throws Exception {

        mockMvc.perform(

                        get("/api/experiments")

                                .param(
                                        "problemId",
                                        problemId
                                )

                                .param(
                                        "algorithm",
                                        "sa"
                                )

                                .param(
                                        "status",
                                        "COMPLETED"
                                )
                )

                .andExpect(status().isOk())

                .andExpect(
                        jsonPath("$.totalElements")
                                .value(1)
                )

                .andExpect(

                        jsonPath("$.items[0].algorithm")

                                .value("sa")
                );
    }

    // Test 04: 실험 상세 조회
    @Test
    void experimentDetail() throws Exception {

        mockMvc.perform(

                        get(
                                "/api/experiments/{id}",

                                sa.getId()
                        )
                )

                .andExpect(status().isOk())

                .andExpect(

                        jsonPath("$.experiment.status")

                                .value("COMPLETED")
                )

                .andExpect(

                        jsonPath("$.parameters.budget")

                                .value(200)
                )

                .andExpect(

                        jsonPath("$.result.verified")

                                .value(true)
                );
    }

    // Test 05: 같은 데이터의 알고리즘 비교
    @Test
    void compareSameProblem() throws Exception {

        compare(
                sa.getId(),
                exact.getId()
        )

                .andExpect(status().isOk())

                .andExpect(

                        jsonPath("$.bestObservedObjective")

                                .value(80)
                )

                .andExpect(

                        jsonPath("$.provenOptimalObjective")

                                .value(80)
                )

                .andExpect(

                        jsonPath(
                                "$.rows[0].optimalityGapPercent"
                        ).value(25.0)
                )

                .andExpect(

                        jsonPath(
                                "$.rows[1].provenOptimal"
                        ).value(true)
                );
    }

    // Test 06: 입력 데이터가 다른 실험 비교 차단
    @Test
    void rejectDifferentProblems() throws Exception {

        compare(

                sa.getId(),

                different.getId()
        )

                .andExpect(
                        status().isBadRequest()
                );
    }

    // Test 07: 미완료 실험 비교 차단
    @Test
    void rejectPendingExperiment() throws Exception {

        compare(

                sa.getId(),

                pending.getId()
        )

                .andExpect(
                        status().isConflict()
                );
    }

    // Test 08: 없는 실험 조회
    @Test
    void missingExperiment() throws Exception {

        mockMvc.perform(

                        get(
                                "/api/experiments/{id}",

                                Long.MAX_VALUE
                        )
                )

                .andExpect(
                        status().isNotFound()
                );
    }

    // Test 09: 잘못된 페이지 요청
    @Test
    void rejectInvalidPage() throws Exception {

        mockMvc.perform(

                        get("/api/experiments")

                                .param("page", "-1")

                                .param("size", "20")
                )

                .andExpect(
                        status().isBadRequest()
                );
    }

    // Test 10: 해를 반환하지 못한 실험 제외
    @Test
    void excludeUnknownSolution() throws Exception {

        compare(

                sa.getId(),

                unknown.getId()
        )

                .andExpect(status().isOk())

                .andExpect(

                        jsonPath("$.bestObservedObjective")

                                .value(100)
                )

                .andExpect(

                        jsonPath("$.provenOptimalObjective")

                                .value(nullValue())
                )

                .andExpect(

                        jsonPath("$.rows[1].hasSolution")

                                .value(false)
                )

                .andExpect(

                        jsonPath("$.rows[1].objectiveValue")

                                .value(nullValue())
                );
    }

    @Test
    void rejectInvalidStatusParameter() throws Exception {

        mockMvc.perform(

                        get("/api/experiments")

                                .param("status", "INVALID")
                )

                .andExpect(status().isBadRequest())

                .andExpect(

                        jsonPath("$.detail")

                                .value(
                                        "Invalid parameter: status"
                                )
                );
    }

    @Test
    void rejectNonNumericPage() throws Exception {

        mockMvc.perform(

                        get("/api/experiments")

                                .param("page", "abc")
                )

                .andExpect(status().isBadRequest())

                .andExpect(

                        jsonPath("$.detail")

                                .value(
                                        "Invalid parameter: page"
                                )
                );
    }
}