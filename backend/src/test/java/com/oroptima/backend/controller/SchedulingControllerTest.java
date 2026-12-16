package com.oroptima.backend.controller;

import com.fasterxml.jackson.databind.ObjectMapper;
import com.fasterxml.jackson.databind.node.ArrayNode;
import com.fasterxml.jackson.databind.node.ObjectNode;

import org.junit.jupiter.api.Test;

import org.springframework.beans.factory.annotation.Autowired;
import org.springframework.beans.factory.annotation.Value;

import org.springframework.boot.test.context.SpringBootTest;
import org.springframework.boot.test.autoconfigure.web.servlet.AutoConfigureMockMvc;

import org.springframework.http.MediaType;

import org.springframework.test.context.ActiveProfiles;
import org.springframework.test.web.servlet.MockMvc;
import org.springframework.test.web.servlet.ResultActions;

import java.nio.file.Files;
import java.nio.file.Path;

import static org.springframework.test.web.servlet.request.MockMvcRequestBuilders.post;

import static org.springframework.test.web.servlet.result.MockMvcResultMatchers.*;

@SpringBootTest
@AutoConfigureMockMvc
@ActiveProfiles("test")
class SchedulingControllerTest {

    @Autowired
    private MockMvc mockMvc;

    @Autowired
    private ObjectMapper mapper;

    @Value("${oroptima.solver.project-root}")
    private String projectRoot;

    // 테스트용 요청 생성
    private ObjectNode createRequest(
            String algorithm
    ) throws Exception {

        Path path = Path.of(projectRoot)
                .resolve(
                        "data/synthetic/small_10.json"
                );

        ObjectNode request =
                mapper.createObjectNode();

        request.put("algorithm", algorithm);

        request.set(
                "problemDocument",

                mapper.readTree(
                        Files.readString(path)
                )
        );

        return request;
    }

    private ObjectNode problem(
            ObjectNode request
    ) {

        return (ObjectNode) request
                .path("problemDocument")
                .path("problem");
    }

    private ResultActions solve(
            ObjectNode request
    ) throws Exception {

        return mockMvc.perform(

                post("/api/scheduling/solve")

                        .contentType(
                                MediaType.APPLICATION_JSON
                        )

                        .content(
                                mapper.writeValueAsString(
                                        request
                                )
                        )
        );
    }

    // Test 01: FIFO 실행
    @Test
    void solveFifo() throws Exception {

        solve(createRequest("fifo"))

                .andExpect(status().isOk())

                .andExpect(
                        jsonPath("$.algorithm")
                                .value("fifo")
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
                        jsonPath("$.schedule.entries")
                                .isArray()
                )

                .andExpect(
                        jsonPath("$.objective")
                                .isNumber()
                );
    }

    // Test 02: SA 실행 및 기본 파라미터
    @Test
    void solveSimulatedAnnealing() throws Exception {

        solve(createRequest("sa"))

                .andExpect(status().isOk())

                .andExpect(
                        jsonPath("$.algorithm")
                                .value("sa")
                )

                .andExpect(
                        jsonPath("$.budget")
                                .value(200)
                )

                .andExpect(
                        jsonPath("$.seed")
                                .value(42)
                )

                .andExpect(
                        jsonPath("$.trace")
                                .isArray()
                )

                .andExpect(
                        jsonPath("$.verified")
                                .value(true)
                );
    }

    // Test 03: CP-SAT 실행
    @Test
    void solveExact() throws Exception {

        ObjectNode request =
                createRequest("cp-sat");

        request.put("timeLimitSeconds", 15);

        ObjectNode problem = problem(request);

        ArrayNode surgeries =
                (ArrayNode) problem.path("surgeries");

        while (surgeries.size() > 1) {

            surgeries.remove(
                    surgeries.size() - 1
            );
        }

        problem.put(
                "id",
                "CONTROLLER-EXACT-TEST"
        );

        solve(request)

                .andExpect(status().isOk())

                .andExpect(
                        jsonPath("$.algorithm")
                                .value("cp-sat")
                )

                .andExpect(
                        jsonPath("$.hasSolution")
                                .value(true)
                )

                .andExpect(
                        jsonPath("$.verification.verified")
                                .value(true)
                );
    }

    // Test 04: 지원하지 않는 알고리즘
    @Test
    void rejectUnknownAlgorithm() throws Exception {

        solve(createRequest("invalid"))

                .andExpect(status().isBadRequest())

                .andExpect(
                        jsonPath("$.status")
                                .value(400)
                );
    }

    // Test 05: 잘못된 탐색 예산
    @Test
    void rejectInvalidBudget() throws Exception {

        ObjectNode request =
                createRequest("sa");

        request.put("budget", 0);

        solve(request)

                .andExpect(status().isBadRequest());
    }

    // Test 06: 문제 데이터 누락
    @Test
    void rejectMissingProblem() throws Exception {

        ObjectNode request =
                createRequest("fifo");

        request.remove("problemDocument");

        solve(request)

                .andExpect(status().isBadRequest());
    }

    // Test 07: CP-SAT 최대 수술 건수 초과
    @Test
    void rejectOversizedExactProblem() throws Exception {

        ObjectNode request =
                createRequest("cp-sat");

        ArrayNode surgeries =
                (ArrayNode) problem(request)
                        .path("surgeries");

        while (surgeries.size() <= 20) {

            ObjectNode extra =
                    ((ObjectNode) surgeries.get(0))
                            .deepCopy();

            extra.put(
                    "id",
                    "EXTRA-" + surgeries.size()
            );

            surgeries.add(extra);
        }

        solve(request)

                .andExpect(status().isBadRequest())

                .andExpect(
                        jsonPath("$.detail")
                                .value(
                                        "surgeries must contain between 1 and 20 items"
                                )
                );
    }

    // Test 08: CP-SAT 소수 가중치 차단
    @Test
    void rejectFractionalExactWeight() throws Exception {

        ObjectNode request =
                createRequest("cp-sat");

        ObjectNode weights =
                (ObjectNode) problem(request)
                        .path("weights");

        weights.put("idle", 1.5);

        solve(request)

                .andExpect(status().isBadRequest())

                .andExpect(
                        jsonPath("$.detail")
                                .value(
                                        "CP-SAT requires integer weights"
                                )
                );
    }

    // Test 09: 잘못된 JSON 문법
    @Test
    void rejectMalformedJson() throws Exception {

        mockMvc.perform(

                        post("/api/scheduling/solve")

                                .contentType(
                                        MediaType.APPLICATION_JSON
                                )

                                .content("{ invalid json")
                )

                .andExpect(status().isBadRequest())

                .andExpect(
                        jsonPath("$.detail")
                                .value("Malformed JSON request")
                );
    }

    // Test 10: 중복 수술 ID 차단
    @Test
    void rejectDuplicateSurgeryId() throws Exception {

        ObjectNode request =
                createRequest("fifo");

        ArrayNode surgeries =
                (ArrayNode) problem(request)
                        .path("surgeries");

        String firstId =
                surgeries.get(0)
                        .path("id")
                        .asText();

        ((ObjectNode) surgeries.get(1))
                .put("id", firstId);

        solve(request)

                .andExpect(status().isBadRequest());
    }
}