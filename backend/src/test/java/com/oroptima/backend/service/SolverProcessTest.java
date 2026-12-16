package com.oroptima.backend.service;

import com.fasterxml.jackson.databind.ObjectMapper;

import com.oroptima.backend.exception.SolverTimeoutException;

import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.io.TempDir;

import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.attribute.PosixFilePermissions;

import static org.assertj.core.api.Assertions.assertThatThrownBy;

class SolverProcessTest {

    private static final String PROBLEM = """
            {
                "schemaVersion": 1,
                "problem": {
                    "id": "PROCESS-TEST",
                    "surgeries": []
                }
            }
            """;

    @TempDir
    Path root;

    // 테스트용 실행 파일 생성
    private SolverService fakeSolver(
            String script,
            int timeout
    ) throws Exception {

        Path executable = root.resolve(

                "engine/build-release/oroptima_solve"
        );

        Files.createDirectories(
                executable.getParent()
        );

        Files.writeString(

                executable,

                "#!/bin/sh\n" + script + "\n"
        );

        Files.setPosixFilePermissions(

                executable,

                PosixFilePermissions.fromString(
                        "rwx------"
                )
        );

        return new SolverService(

                new ObjectMapper(),

                root.toString(),

                "/usr/bin/python3",

                timeout
        );
    }

    // Test 01: 프로세스 비정상 종료
    @Test
    void detectNonZeroExitCode() throws Exception {

        SolverService solver = fakeSolver(

                """
                echo "Simulated engine failure" >&2
                exit 17
                """,

                5
        );

        assertThatThrownBy(

                () -> solver.solve(

                        PROBLEM,

                        "fifo",

                        100,

                        42,

                        10,

                        1
                )

        ).isInstanceOf(
                IllegalStateException.class

        ).hasMessageContaining(
                "exit code 17"
        );
    }

    // Test 02: 실행 시간 초과
    @Test
    void detectTimeout() throws Exception {

        SolverService solver = fakeSolver(

                "exec sleep 15",

                1
        );

        assertThatThrownBy(

                () -> solver.solve(

                        PROBLEM,

                        "fifo",

                        100,

                        42,

                        10,

                        1
                )

        ).isInstanceOf(
                SolverTimeoutException.class
        );
    }

    // Test 03: 결과 파일 누락
    @Test
    void detectMissingResult() throws Exception {

        SolverService solver = fakeSolver(

                "exit 0",

                5
        );

        assertThatThrownBy(

                () -> solver.solve(

                        PROBLEM,

                        "fifo",

                        100,

                        42,

                        10,

                        1
                )

        ).isInstanceOf(
                IllegalStateException.class

        ).hasMessageContaining(
                "did not produce a result file"
        );
    }

    // Test 04: 잘못된 결과 JSON
    @Test
    void detectMalformedResult() throws Exception {

        SolverService solver = fakeSolver(

                """
                printf '{ invalid json' > "$3"
                exit 0
                """,

                5
        );

        assertThatThrownBy(

                () -> solver.solve(

                        PROBLEM,

                        "fifo",

                        100,

                        42,

                        10,

                        1
                )

        ).isInstanceOf(
                IllegalStateException.class

        ).hasMessageContaining(
                "Solver file or process error"
        );
    }
}