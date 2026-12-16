package com.oroptima.backend.service;

import com.fasterxml.jackson.databind.ObjectMapper;
import com.fasterxml.jackson.databind.node.ObjectNode;

import com.oroptima.backend.dto.JobResponse;
import com.oroptima.backend.dto.SolveRequest;
import com.oroptima.backend.entity.ExperimentStatus;

import org.junit.jupiter.api.BeforeEach;
import org.junit.jupiter.api.Test;

import org.mockito.ArgumentCaptor;

import org.springframework.core.task.TaskExecutor;
import org.springframework.http.HttpStatus;
import org.springframework.web.server.ResponseStatusException;

import java.time.Instant;
import java.util.concurrent.RejectedExecutionException;

import static org.assertj.core.api.Assertions.assertThat;

import static org.junit.jupiter.api.Assertions.assertThrows;

import static org.mockito.ArgumentMatchers.*;
import static org.mockito.Mockito.*;

class SchedulingJobServiceTest {

    private SchedulingService schedulingService;

    private JobPersistenceService persistenceService;

    private TaskExecutor executor;

    private SchedulingJobService jobService;

    private ObjectMapper mapper;

    private SolveRequest request;

    @BeforeEach
    void setup() {

        mapper = new ObjectMapper();

        schedulingService =
                mock(SchedulingService.class);

        persistenceService =
                mock(JobPersistenceService.class);

        executor = mock(TaskExecutor.class);

        jobService = new SchedulingJobService(

                schedulingService,

                persistenceService,

                executor
        );

        request = new SolveRequest(

                "fifo",

                100,

                42,

                15,

                1,

                mapper.createObjectNode()
                        .put("original", true)
        );

        JobResponse pending = new JobResponse(

                7L,

                3L,

                "TEST-PROBLEM",

                "fifo",

                ExperimentStatus.PENDING,

                42L,

                null,

                null,

                Instant.now(),

                null,

                null,

                null,

                null
        );

        when(

                persistenceService.create(
                        any(SolveRequest.class)
                )

        ).thenReturn(pending);
    }

    // Test 01: 작업 제출 및 실행 결과 저장
    @Test
    void submitAndCompleteJob() {

        ObjectNode result = mapper
                .createObjectNode()

                .put("status", "FEASIBLE");

        when(

                schedulingService.solveQueued(

                        any(SolveRequest.class),

                        any(Runnable.class)
                )

        ).thenAnswer(invocation -> {

            SolveRequest snapshot =
                    invocation.getArgument(0);

            assertThat(

                    snapshot.problemDocument()
                            .path("original")
                            .asBoolean()

            ).isTrue();

            Runnable onStart =
                    invocation.getArgument(1);

            onStart.run();

            return result;
        });

        JobResponse job =
                jobService.submit(request);

        assertThat(

                job.status()

        ).isEqualTo(
                ExperimentStatus.PENDING
        );

        ArgumentCaptor<Runnable> task =
                ArgumentCaptor.forClass(
                        Runnable.class
                );

        verify(executor)
                .execute(task.capture());

        // 원본 요청 변경이 실행용 스냅샷에 영향을 주면 안 된다.
        ((ObjectNode) request.problemDocument())

                .put("original", false);

        task.getValue().run();

        verify(persistenceService)

                .markRunning(7L);

        verify(persistenceService)

                .complete(7L, result);
    }

    // Test 02: 대기열 초과 처리
    @Test
    void rejectFullQueue() {

        doThrow(

                new RejectedExecutionException(
                        "Queue full"
                )

        ).when(executor)

                .execute(any(Runnable.class));

        ResponseStatusException error =
                assertThrows(

                        ResponseStatusException.class,

                        () -> jobService.submit(request)
                );

        assertThat(

                error.getStatusCode().value()

        ).isEqualTo(429);

        verify(persistenceService)

                .fail(

                        eq(7L),

                        anyString()
                );
    }

    // Test 03: 백그라운드 작업 실패 처리
    @Test
    void failedBackgroundJob() {

        when(

                schedulingService.solveQueued(

                        any(SolveRequest.class),

                        any(Runnable.class)
                )

        ).thenAnswer(invocation -> {

            Runnable onStart =
                    invocation.getArgument(1);

            onStart.run();

            throw new ResponseStatusException(

                    HttpStatus.BAD_GATEWAY,

                    "Solver execution failed"
            );
        });

        jobService.submit(request);

        ArgumentCaptor<Runnable> task =
                ArgumentCaptor.forClass(
                        Runnable.class
                );

        verify(executor)
                .execute(task.capture());

        task.getValue().run();

        verify(persistenceService)

                .markRunning(7L);

        verify(persistenceService)

                .fail(

                        7L,

                        "Solver execution failed"
                );

        verify(
                persistenceService,
                never()
        ).complete(

                anyLong(),

                any(ObjectNode.class)
        );
    }
}