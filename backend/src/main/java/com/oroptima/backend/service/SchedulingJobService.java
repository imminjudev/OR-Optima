package com.oroptima.backend.service;

import com.fasterxml.jackson.databind.node.ObjectNode;

import com.oroptima.backend.dto.JobResponse;
import com.oroptima.backend.dto.SolveRequest;

import org.slf4j.Logger;
import org.slf4j.LoggerFactory;

import org.springframework.beans.factory.annotation.Qualifier;
import org.springframework.core.task.TaskExecutor;

import org.springframework.http.HttpStatus;
import org.springframework.stereotype.Service;
import org.springframework.web.server.ResponseStatusException;

import java.util.concurrent.RejectedExecutionException;

@Service
public class SchedulingJobService {

    private static final Logger log =
            LoggerFactory.getLogger(
                    SchedulingJobService.class
            );

    private final SchedulingService schedulingService;

    private final JobPersistenceService persistenceService;

    private final TaskExecutor executor;

    public SchedulingJobService(
            SchedulingService schedulingService,

            JobPersistenceService persistenceService,

            @Qualifier("schedulingJobExecutor")
            TaskExecutor executor
    ) {

        this.schedulingService = schedulingService;
        this.persistenceService = persistenceService;
        this.executor = executor;
    }

    // 작업 제출
    public JobResponse submit(
            SolveRequest request
    ) {

        // 1. 요청 검증
        schedulingService.validateRequest(request);

        // 2. 변경되지 않는 실행용 요청 스냅샷 생성
        SolveRequest snapshot = new SolveRequest(

                request.algorithm(),

                request.budget(),

                request.seed(),

                request.timeLimitSeconds(),

                request.workers(),

                request.problemDocument().deepCopy()
        );

        // 3. MySQL에 PENDING 작업 등록
        JobResponse job =
                persistenceService.create(snapshot);

        Long jobId = job.jobId();

        // 4. 스레드 풀에 작업 제출
        try {

            executor.execute(

                    () -> runJob(
                            jobId,
                            snapshot
                    )
            );

        } catch (RejectedExecutionException exception) {

            persistenceService.fail(

                    jobId,

                    "Scheduling job queue is full or unavailable"
            );

            throw new ResponseStatusException(

                    HttpStatus.TOO_MANY_REQUESTS,

                    "Scheduling job queue is full or unavailable"
            );
        }

        // 5. 실행 완료를 기다리지 않고 즉시 반환
        return job;
    }

    // 백그라운드 스레드에서 실행
    private void runJob(
            Long jobId,
            SolveRequest request
    ) {

        try {

            ObjectNode result =
                    schedulingService.solveQueued(

                            request,

                            () -> persistenceService
                                    .markRunning(jobId)
                    );

            // 결과 저장 및 COMPLETED 전환
            persistenceService.complete(

                    jobId,

                    result
            );

            log.info(

                    "Job {} completed successfully",

                    jobId
            );

        } catch (RuntimeException exception) {

            log.error(

                    "Job {} failed",

                    jobId,

                    exception
            );

            String message = "Scheduling job failed";

            if (exception instanceof ResponseStatusException error
                    && error.getReason() != null) {

                message = error.getReason();
            }

            try {

                persistenceService.fail(

                        jobId,

                        message
                );

            } catch (RuntimeException persistenceError) {

                log.error(

                        "Could not save failure status for job {}",

                        jobId,

                        persistenceError
                );
            }
        }
    }

    // 작업 상태 조회
    public JobResponse get(Long jobId) {

        return persistenceService.get(jobId);
    }
}