package com.oroptima.backend.service;

import com.fasterxml.jackson.databind.node.ObjectNode;

import com.oroptima.backend.dto.RobustOptions;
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
            LoggerFactory.getLogger(SchedulingService.class);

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

    public void validateRequest(SolveRequest request) {

        RobustOptions.resolve(
                request.algorithm(),
                request.budget(),
                request.robustOptions()
        );

        validator.validate(
                request.problemDocument(),
                request.algorithm()
        );

        if (!solverService.isAvailable(request.algorithm())) {

            throw new ResponseStatusException(
                    HttpStatus.SERVICE_UNAVAILABLE,
                    "Solver is not available"
            );
        }
    }

    public ObjectNode solve(SolveRequest request) {

        validateRequest(request);

        if (!executionPermit.tryAcquire()) {

            throw new ResponseStatusException(
                    HttpStatus.TOO_MANY_REQUESTS,
                    "Another scheduling request is running"
            );
        }

        return execute(request, () -> {});
    }

    public ObjectNode solveQueued(
            SolveRequest request,
            Runnable onStart
    ) {

        validateRequest(request);

        try {

            executionPermit.acquire();

        } catch (InterruptedException exception) {

            Thread.currentThread().interrupt();

            throw new IllegalStateException(
                    "Scheduling request interrupted",
                    exception
            );
        }

        return execute(request, onStart);
    }

    private ObjectNode execute(
            SolveRequest request,
            Runnable onStart
    ) {

        try {

            onStart.run();

            log.info(
                    "Scheduling started: algorithm={}, budget={}, seed={}",
                    request.algorithm(),
                    request.budget(),
                    request.seed()
            );

            ObjectNode result;

            if ("robust-sa".equals(request.algorithm())) {

                log.info(
                        "Robust SA options: {}",
                        request.robustOptions()
                );

                result = solverService.solve(
                        request.problemDocument().toString(),
                        request.algorithm(),
                        request.budget(),
                        request.seed(),
                        request.timeLimitSeconds(),
                        request.workers(),
                        request.robustOptions()
                );

            } else {

                // 기존 알고리즘 호출 인터페이스 유지
                result = solverService.solve(
                        request.problemDocument().toString(),
                        request.algorithm(),
                        request.budget(),
                        request.seed(),
                        request.timeLimitSeconds(),
                        request.workers()
                );
            }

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

        } catch (IllegalStateException exception) {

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