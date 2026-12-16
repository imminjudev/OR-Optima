package com.oroptima.backend.service;

import com.fasterxml.jackson.databind.node.ObjectNode;

import com.oroptima.backend.dto.SolveRequest;
import com.oroptima.backend.validation.ProblemValidator;
import com.oroptima.backend.exception.SolverTimeoutException;

import org.slf4j.Logger;
import org.slf4j.LoggerFactory;

import org.springframework.http.HttpStatus;
import org.springframework.stereotype.Service;
import org.springframework.web.server.ResponseStatusException;

import java.util.concurrent.Semaphore;

@Service
public class SchedulingService {

    private static final Logger log =
            LoggerFactory.getLogger(
                    SchedulingService.class
            );

    private final SolverService solverService;

    private final ProblemValidator validator;

    private final Semaphore executionPermit =
            new Semaphore(1, true);

    public SchedulingService(
            SolverService solverService,

            ProblemValidator validator
    ) {

        this.solverService = solverService;
        this.validator = validator;
    }

    // 공통 요청 검증
    public void validateRequest(
            SolveRequest request
    ) {

        validator.validate(

                request.problemDocument(),

                request.algorithm()
        );

        if (!solverService.isAvailable(
                request.algorithm()
        )) {

            throw new ResponseStatusException(

                    HttpStatus.SERVICE_UNAVAILABLE,

                    "Solver is not available"
            );
        }
    }

    // 기존 동기식 실행
    public ObjectNode solve(
            SolveRequest request
    ) {

        validateRequest(request);

        if (!executionPermit.tryAcquire()) {

            throw new ResponseStatusException(

                    HttpStatus.TOO_MANY_REQUESTS,

                    "Another scheduling request is running"
            );
        }

        return execute(
                request,
                () -> {}
        );
    }

    // 비동기 작업용 실행
    public ObjectNode solveQueued(
            SolveRequest request,
            Runnable onStart
    ) {

        validateRequest(request);

        try {

            // 기존 실행이 끝날 때까지 대기
            executionPermit.acquire();

        } catch (InterruptedException exception) {

            Thread.currentThread().interrupt();

            throw new IllegalStateException(

                    "Scheduling request interrupted",

                    exception
            );
        }

        return execute(
                request,
                onStart
        );
    }

    // 동기식과 비동기식에서 공통 사용
    private ObjectNode execute(
            SolveRequest request,
            Runnable onStart
    ) {

        try {

            // 실행 권한을 얻은 후 RUNNING으로 전환
            onStart.run();

            log.info(

                    "Scheduling started: algorithm={}, budget={}, seed={}",

                    request.algorithm(),

                    request.budget(),

                    request.seed()
            );

            ObjectNode result = solverService.solve(

                    request.problemDocument()
                            .toString(),

                    request.algorithm(),

                    request.budget(),

                    request.seed(),

                    request.timeLimitSeconds(),

                    request.workers()
            );

            log.info(

                    "Scheduling completed: algorithm={}, status={}",

                    request.algorithm(),

                    result.path("status").asText()
            );

            return result;

        } catch (SolverTimeoutException exception) {

            log.warn(
                    "Solver timed out: {}",
                    request.algorithm()
            );

            throw new ResponseStatusException(

                    HttpStatus.GATEWAY_TIMEOUT,

                    "Solver execution timed out",

                    exception
            );
        }
        
        catch (IllegalStateException exception) {

            log.error(

                    "Scheduling failed: {}",

                    request.algorithm(),

                    exception
            );

            throw new ResponseStatusException(

                    HttpStatus.BAD_GATEWAY,

                    "Solver execution failed",

                    exception
            );

        } finally {

            executionPermit.release();
        }
    }
}