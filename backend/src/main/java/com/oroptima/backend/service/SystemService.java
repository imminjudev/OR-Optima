package com.oroptima.backend.service;

import com.oroptima.backend.dto.AlgorithmInfo;
import com.oroptima.backend.dto.HealthResponse;

import org.springframework.beans.factory.annotation.Value;
import org.springframework.dao.DataAccessException;
import org.springframework.jdbc.core.JdbcTemplate;
import org.springframework.stereotype.Service;

import java.util.List;

@Service
public class SystemService {

    private final String applicationName;

    private final String version;

    private final JdbcTemplate jdbcTemplate;

    private final SolverService solverService;

    public SystemService(
            @Value("${spring.application.name}")
            String applicationName,

            @Value("${oroptima.backend.version}")
            String version,

            JdbcTemplate jdbcTemplate,

            SolverService solverService
    ) {

        this.applicationName = applicationName;

        this.version = version;

        this.jdbcTemplate = jdbcTemplate;

        this.solverService = solverService;
    }

    public HealthResponse getHealth() {

        boolean databaseIntegrated =
                checkDatabase();

        boolean engineIntegrated =
                solverService.allAvailable();

        String status =
                databaseIntegrated && engineIntegrated
                        ? "UP"
                        : "DEGRADED";

        return new HealthResponse(
                applicationName,

                status,

                version,

                engineIntegrated,

                databaseIntegrated
        );
    }

    private boolean checkDatabase() {

        try {

            Integer result =
                    jdbcTemplate.queryForObject(
                            "SELECT 1",
                            Integer.class
                    );

            return Integer.valueOf(1).equals(result);

        } catch (DataAccessException exception) {

            return false;
        }
    }

    private AlgorithmInfo algorithm(
            String code,
            String name,
            String category,
            String language
    ) {

        return new AlgorithmInfo(
                code,

                name,

                category,

                language,

                solverService.isAvailable(code)
        );
    }

    public List<AlgorithmInfo> getAlgorithms() {

        return List.of(

                algorithm(
                        "fifo",
                        "First In First Out",
                        "HEURISTIC",
                        "C++"
                ),

                algorithm(
                        "spt",
                        "Shortest Processing Time",
                        "HEURISTIC",
                        "C++"
                ),

                algorithm(
                        "priority",
                        "Priority Scheduling",
                        "HEURISTIC",
                        "C++"
                ),

                algorithm(
                        "greedy",
                        "Greedy Local Search",
                        "HEURISTIC",
                        "C++"
                ),

                algorithm(
                        "sa",
                        "Simulated Annealing",
                        "METAHEURISTIC",
                        "C++"
                ),

                algorithm(
                        "ga",
                        "Genetic Algorithm",
                        "METAHEURISTIC",
                        "C++"
                ),

                algorithm(
                        "ga-ls",
                        "Genetic Algorithm + Local Search",
                        "METAHEURISTIC",
                        "C++"
                ),

                algorithm(
                        "robust-sa",
                        "Robust Simulated Annealing",
                        "METAHEURISTIC",
                        "C++"
                ),

                algorithm(
                        "cp-sat",
                        "Constraint Programming CP-SAT",
                        "EXACT",
                        "Python"
                )
        );
    }
}