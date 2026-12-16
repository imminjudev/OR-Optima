package com.oroptima.backend.service;

import com.fasterxml.jackson.databind.node.ObjectNode;

import com.oroptima.backend.dto.SolveRequest;
import com.oroptima.backend.validation.ProblemValidator;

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
            new Semaphore(1);

    public SchedulingService(
            SolverService solverService,
            ProblemValidator validator
    ) {

        this.solverService = solverService;
        this.validator = validator;
    }

    public ObjectNode solve(SolveRequest request) {

        // 1. 문제 인스턴스 검증
        validator.validate(
                request.problemDocument(),
                request.algorithm()
        );

        // 2. 솔버 실행 가능 여부 확인
        if (!solverService.isAvailable(
                request.algorithm()
        )) {

            throw new ResponseStatusException(
                    HttpStatus.SERVICE_UNAVAILABLE,

                    "Solver is not available"
            );
        }

        // 3. 동시 실행 제한
        if (!executionPermit.tryAcquire()) {

            throw new ResponseStatusException(
                    HttpStatus.TOO_MANY_REQUESTS,

                    "Another scheduling request is running"
            );
        }

        try {

            log.info(
                    "Scheduling started: algorithm={}, budget={}, seed={}",

                    request.algorithm(),
                    request.budget(),
                    request.seed()
            );

            // 4. 기존 C++ / Python 엔진 실행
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