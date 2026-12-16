package com.oroptima.backend.service;

import com.fasterxml.jackson.databind.ObjectMapper;
import com.fasterxml.jackson.databind.node.ObjectNode;

import com.oroptima.backend.dto.SolveRequest;
import com.oroptima.backend.exception.SolverTimeoutException;
import com.oroptima.backend.validation.ProblemValidator;

import org.junit.jupiter.api.BeforeEach;
import org.junit.jupiter.api.Test;

import org.springframework.web.server.ResponseStatusException;

import java.util.concurrent.*;

import static org.assertj.core.api.Assertions.assertThat;

import static org.junit.jupiter.api.Assertions.assertThrows;

import static org.mockito.ArgumentMatchers.*;
import static org.mockito.Mockito.*;

class SchedulingServiceTest {

    private SolverService solver;

    private SchedulingService service;

    private SolveRequest request;

    private ObjectNode result;

    @BeforeEach
    void setup() {

        ObjectMapper mapper =
                new ObjectMapper();

        solver = mock(SolverService.class);

        ProblemValidator validator =
                mock(ProblemValidator.class);

        service = new SchedulingService(

                solver,

                validator
        );

        request = new SolveRequest(

                "fifo",

                100,

                42,

                15,

                1,

                mapper.createObjectNode()
        );

        result = mapper.createObjectNode();

        result.put(
                "status",
                "FEASIBLE"
        );

        when(
                solver.isAvailable("fifo")
        ).thenReturn(true);
    }

    // Test 01: 실행 파일 사용 불가
    @Test
    void unavailableSolver() {

        when(
                solver.isAvailable("fifo")
        ).thenReturn(false);

        ResponseStatusException error =
                assertThrows(

                        ResponseStatusException.class,

                        () -> service.solve(request)
                );

        assertThat(
                error.getStatusCode().value()
        ).isEqualTo(503);
    }

    // Test 02: 엔진 실패 및 실행 권한 반환
    @Test
    void releasePermitAfterFailure() {

        when(
                solver.solve(

                        anyString(),

                        anyString(),

                        anyInt(),

                        anyInt(),

                        anyInt(),

                        anyInt()
                )
        )

                .thenThrow(
                        new IllegalStateException(
                                "Engine failure"
                        )
                )

                .thenReturn(result);

        ResponseStatusException error =
                assertThrows(

                        ResponseStatusException.class,

                        () -> service.solve(request)
                );

        assertThat(
                error.getStatusCode().value()
        ).isEqualTo(502);

        // 실패 후 새로운 요청도 실행될 수 있어야 한다.
        assertThat(

                service.solve(request)

        ).isEqualTo(result);
    }

    // Test 03: 시간 초과 오류
    @Test
    void solverTimeout() {

        when(
                solver.solve(

                        anyString(),

                        anyString(),

                        anyInt(),

                        anyInt(),

                        anyInt(),

                        anyInt()
                )
        ).thenThrow(

                new SolverTimeoutException(

                        "Solver execution timed out"
                )
        );

        ResponseStatusException error =
                assertThrows(

                        ResponseStatusException.class,

                        () -> service.solve(request)
                );

        assertThat(
                error.getStatusCode().value()
        ).isEqualTo(504);
    }

    // Test 04: 동시 요청 제한
    @Test
    void rejectConcurrentRequest() throws Exception {

        CountDownLatch started =
                new CountDownLatch(1);

        CountDownLatch release =
                new CountDownLatch(1);

        when(
                solver.solve(

                        anyString(),

                        anyString(),

                        anyInt(),

                        anyInt(),

                        anyInt(),

                        anyInt()
                )
        ).thenAnswer(invocation -> {

            started.countDown();

            if (!release.await(
                    5,
                    TimeUnit.SECONDS
            )) {

                throw new IllegalStateException(
                        "Test timeout"
                );
            }

            return result;
        });

        ExecutorService executor =
                Executors.newSingleThreadExecutor();

        try {

            Future<ObjectNode> first =
                    executor.submit(
                            () -> service.solve(request)
                    );

            assertThat(

                    started.await(
                            5,
                            TimeUnit.SECONDS
                    )

            ).isTrue();

            ResponseStatusException error =
                    assertThrows(

                            ResponseStatusException.class,

                            () -> service.solve(request)
                    );

            assertThat(
                    error.getStatusCode().value()
            ).isEqualTo(429);

            release.countDown();

            assertThat(

                    first.get(
                            5,
                            TimeUnit.SECONDS
                    )

            ).isEqualTo(result);

        } finally {

            release.countDown();

            executor.shutdownNow();
        }
    }
}