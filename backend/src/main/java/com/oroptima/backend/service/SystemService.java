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

    public SystemService(
            @Value("${spring.application.name}")
            String applicationName,

            @Value("${oroptima.backend.version}")
            String version,

            JdbcTemplate jdbcTemplate
    ) {
        this.applicationName = applicationName;
        this.version = version;
        this.jdbcTemplate = jdbcTemplate;
    }

    public HealthResponse getHealth() {

        boolean databaseIntegrated = checkDatabase();

        return new HealthResponse(
                applicationName,
                databaseIntegrated ? "UP" : "DEGRADED",
                version,
                false,
                databaseIntegrated
        );
    }

    private boolean checkDatabase() {

        try {
            Integer result = jdbcTemplate.queryForObject(
                    "SELECT 1",
                    Integer.class
            );

            return Integer.valueOf(1).equals(result);

        } catch (DataAccessException exception) {
            return false;
        }
    }

    public List<AlgorithmInfo> getAlgorithms() {

        return List.of(

                new AlgorithmInfo(
                        "fifo",
                        "First In First Out",
                        "HEURISTIC",
                        "C++",
                        false
                ),

                new AlgorithmInfo(
                        "spt",
                        "Shortest Processing Time",
                        "HEURISTIC",
                        "C++",
                        false
                ),

                new AlgorithmInfo(
                        "priority",
                        "Priority Scheduling",
                        "HEURISTIC",
                        "C++",
                        false
                ),

                new AlgorithmInfo(
                        "greedy",
                        "Greedy Local Search",
                        "HEURISTIC",
                        "C++",
                        false
                ),

                new AlgorithmInfo(
                        "sa",
                        "Simulated Annealing",
                        "METAHEURISTIC",
                        "C++",
                        false
                ),

                new AlgorithmInfo(
                        "ga",
                        "Genetic Algorithm",
                        "METAHEURISTIC",
                        "C++",
                        false
                ),

                new AlgorithmInfo(
                        "ga-ls",
                        "Genetic Algorithm + Local Search",
                        "METAHEURISTIC",
                        "C++",
                        false
                ),

                new AlgorithmInfo(
                        "cp-sat",
                        "Constraint Programming CP-SAT",
                        "EXACT",
                        "Python",
                        false
                )
        );
    }
}