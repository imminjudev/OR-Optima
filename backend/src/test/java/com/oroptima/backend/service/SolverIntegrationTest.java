package com.oroptima.backend.service;

import com.fasterxml.jackson.databind.JsonNode;
import com.fasterxml.jackson.databind.ObjectMapper;
import com.fasterxml.jackson.databind.node.ArrayNode;
import com.fasterxml.jackson.databind.node.ObjectNode;

import org.junit.jupiter.api.Test;
import org.junit.jupiter.params.ParameterizedTest;
import org.junit.jupiter.params.provider.ValueSource;

import org.springframework.beans.factory.annotation.Autowired;
import org.springframework.beans.factory.annotation.Value;

import org.springframework.boot.test.context.SpringBootTest;
import org.springframework.test.context.ActiveProfiles;

import java.nio.file.Files;
import java.nio.file.Path;

import static org.assertj.core.api.Assertions.assertThat;
import static org.assertj.core.api.Assertions.assertThatThrownBy;

@SpringBootTest
@ActiveProfiles("test")
class SolverIntegrationTest {

    @Autowired
    private SolverService solverService;

    @Autowired
    private ObjectMapper mapper;

    @Value("${oroptima.solver.project-root}")
    private String projectRoot;

    private String loadProblem() throws Exception {

        Path path = Path.of(projectRoot)
                .resolve("data/synthetic/small_10.json");

        return Files.readString(path);
    }

    // Test 01~07: C++ 알고리즘 7종
    @ParameterizedTest
    @ValueSource(strings = {
            "fifo",
            "spt",
            "priority",
            "greedy",
            "sa",
            "ga",
            "ga-ls"
    })
    void runCppAlgorithm(
            String algorithm
    ) throws Exception {

        assertThat(
                solverService.isAvailable(algorithm)
        ).isTrue();

        ObjectNode result = solverService.solve(
                loadProblem(),
                algorithm,
                200,
                42,
                15,
                1
        );

        assertThat(
                result.path("algorithm").asText()
        ).isEqualTo(algorithm);

        assertThat(
                result.path("schemaVersion").asInt()
        ).isEqualTo(1);

        assertThat(
                result.path("status").asText()
        ).isEqualTo("FEASIBLE");

        assertThat(
                result.path("hasSolution").asBoolean()
        ).isTrue();

        assertThat(
                result.path("verified").asBoolean()
        ).isTrue();

        assertThat(
                result.path("objective").isNumber()
        ).isTrue();

        assertThat(
                result.path("schedule")
                        .path("entries")
                        .isArray()
        ).isTrue();

        assertThat(
                result.path("assigned").asInt()
                        + result.path("unassigned").asInt()
        ).isEqualTo(10);

        assertThat(
                result.path("elapsedMs").asDouble()
        ).isGreaterThanOrEqualTo(0.0);
    }

    // Test 08: Python CP-SAT + C++ 결과 검증
    @Test
    void runExactSolver() throws Exception {

        assertThat(
                solverService.isAvailable("cp-sat")
        ).isTrue();

        ObjectNode input = (ObjectNode)
                mapper.readTree(loadProblem());

        ObjectNode problem = (ObjectNode)
                input.path("problem");

        ArrayNode surgeries = (ArrayNode)
                problem.path("surgeries");

        // 통합 테스트는 실행시간 단축을 위해
        // 수술 1건만 사용한다.
        while (surgeries.size() > 1) {

            surgeries.remove(
                    surgeries.size() - 1
            );
        }

        problem.put(
                "id",
                "BACKEND-CP-SAT-TEST"
        );

        JsonNode result = solverService.solve(
                mapper.writeValueAsString(input),
                "cp-sat",
                200,
                42,
                15,
                1
        );

        assertThat(
                result.path("algorithm").asText()
        ).isEqualTo("cp-sat");

        assertThat(
                result.path("status").asText()
        ).isIn("OPTIMAL", "FEASIBLE");

        assertThat(
                result.path("verified").asBoolean()
        ).isTrue();

        assertThat(
                result.path("verification")
                        .path("verified")
                        .asBoolean()
        ).isTrue();

        assertThat(
                result.path("objective").isNumber()
        ).isTrue();

        assertThat(
                result.path("assigned").asInt()
                        + result.path("unassigned").asInt()
        ).isEqualTo(1);
    }

    // Test 09: 지원하지 않는 알고리즘 차단
    @Test
    void rejectInvalidAlgorithm() {

        assertThatThrownBy(
                () -> solverService.solve(
                        "{}",
                        "invalid-algorithm",
                        200,
                        42,
                        15,
                        1
                )

        ).isInstanceOf(
                IllegalArgumentException.class
        );
    }
}