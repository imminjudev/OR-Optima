package com.oroptima.backend.service;

import com.fasterxml.jackson.core.JsonProcessingException;
import com.fasterxml.jackson.databind.JsonNode;
import com.fasterxml.jackson.databind.ObjectMapper;
import com.fasterxml.jackson.databind.node.ObjectNode;

import com.oroptima.backend.dto.JobResponse;
import com.oroptima.backend.dto.SolveRequest;

import com.oroptima.backend.entity.ExperimentStatus;
import com.oroptima.backend.entity.ProblemDataset;
import com.oroptima.backend.entity.SchedulingExperiment;

import com.oroptima.backend.repository.ProblemDatasetRepository;
import com.oroptima.backend.repository.SchedulingExperimentRepository;

import org.slf4j.Logger;
import org.slf4j.LoggerFactory;

import org.springframework.http.HttpStatus;
import org.springframework.stereotype.Service;
import org.springframework.transaction.annotation.Transactional;
import org.springframework.web.server.ResponseStatusException;

import java.math.BigDecimal;

@Service
public class JobPersistenceService {

    private static final Logger log =
            LoggerFactory.getLogger(
                    JobPersistenceService.class
            );

    private final ProblemDatasetRepository datasetRepository;

    private final SchedulingExperimentRepository experimentRepository;

    private final ObjectMapper mapper;

    public JobPersistenceService(
            ProblemDatasetRepository datasetRepository,

            SchedulingExperimentRepository experimentRepository,

            ObjectMapper mapper
    ) {

        this.datasetRepository = datasetRepository;
        this.experimentRepository = experimentRepository;
        this.mapper = mapper;
    }

    // 1. 작업 생성
    @Transactional
    public JobResponse create(SolveRequest request) {

        String problemId = request.problemDocument()
                .path("problem")
                .path("id")
                .asText();

        ProblemDataset dataset =
                datasetRepository.save(
                        new ProblemDataset(
                                problemId,

                                request.problemDocument()
                                        .toString()
                        )
                );

        ObjectNode parameters =
                mapper.createObjectNode();

        parameters.put(
                "budget",
                request.budget()
        );

        parameters.put(
                "seed",
                request.seed()
        );

        parameters.put(
                "timeLimitSeconds",
                request.timeLimitSeconds()
        );

        parameters.put(
                "workers",
                request.workers()
        );

        SchedulingExperiment experiment =
                new SchedulingExperiment(

                        dataset,

                        request.algorithm(),

                        request.seed(),

                        parameters.toString()
                );

        SchedulingExperiment saved =
                experimentRepository.saveAndFlush(
                        experiment
                );

        return toResponse(saved);
    }

    // 2. 작업 실행 상태 변경
    @Transactional
    public void markRunning(Long jobId) {

        SchedulingExperiment experiment =
                findExperiment(jobId);

        experiment.markRunning();
    }

    // 3. 실행 완료 및 결과 저장
    @Transactional
    public void complete(
            Long jobId,
            ObjectNode result
    ) {

        SchedulingExperiment experiment =
                findExperiment(jobId);

        JsonNode objectiveNode =
                result.path("objective");

        BigDecimal objective =
                objectiveNode.isNumber()
                        ? objectiveNode.decimalValue()
                        : null;

        double runtime =
                result.path("elapsedMs")
                        .asDouble(Double.NaN);

        experiment.complete(

                objective,

                runtime,

                result.toString()
        );
    }

    // 4. 실행 실패 처리
    @Transactional
    public void fail(
            Long jobId,
            String message
    ) {

        SchedulingExperiment experiment =
                findExperiment(jobId);

        if (experiment.getStatus() == ExperimentStatus.PENDING
                || experiment.getStatus() == ExperimentStatus.RUNNING) {

            experiment.fail(message);
        }
    }

    // 5. 작업 상태 조회
    @Transactional(readOnly = true)
    public JobResponse get(Long jobId) {

        return toResponse(
                findExperiment(jobId)
        );
    }

    // 6. 서버 재시작 시 미완료 작업 정리
    @Transactional
    public void recoverInterruptedJobs() {

        int recovered = 0;

        for (ExperimentStatus status : new ExperimentStatus[] {
                ExperimentStatus.PENDING,
                ExperimentStatus.RUNNING
        }) {

            var experiments = experimentRepository
                    .findByStatusOrderByIdDesc(status);

            for (SchedulingExperiment experiment : experiments) {

                experiment.fail(
                        "Backend restarted before job completion"
                );

                recovered++;
            }
        }

        if (recovered > 0) {

            log.warn(
                    "Recovered {} interrupted jobs",
                    recovered
            );
        }
    }

    private SchedulingExperiment findExperiment(
            Long jobId
    ) {

        return experimentRepository
                .findById(jobId)

                .orElseThrow(
                        () -> new ResponseStatusException(

                                HttpStatus.NOT_FOUND,

                                "Job not found: " + jobId
                        )
                );
    }

    private JobResponse toResponse(
            SchedulingExperiment experiment
    ) {

        JsonNode result = null;

        if (experiment.getResultJson() != null) {

            try {

                result = mapper.readTree(
                        experiment.getResultJson()
                );

            } catch (JsonProcessingException exception) {

                throw new IllegalStateException(

                        "Invalid stored result JSON",

                        exception
                );
            }
        }

        return new JobResponse(

                experiment.getId(),

                experiment.getDataset().getId(),

                experiment.getDataset().getProblemId(),

                experiment.getAlgorithm(),

                experiment.getStatus(),

                experiment.getSeed(),

                experiment.getObjectiveValue(),

                experiment.getRuntimeMillis(),

                experiment.getCreatedAt(),

                experiment.getStartedAt(),

                experiment.getCompletedAt(),

                experiment.getErrorMessage(),

                result
        );
    }
}