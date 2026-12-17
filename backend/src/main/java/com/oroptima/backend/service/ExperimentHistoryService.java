package com.oroptima.backend.service;

import com.fasterxml.jackson.core.JsonProcessingException;
import com.fasterxml.jackson.databind.JsonNode;
import com.fasterxml.jackson.databind.ObjectMapper;

import com.oroptima.backend.dto.DatasetSummary;
import com.oroptima.backend.dto.ExperimentSummary;
import com.oroptima.backend.dto.HistoryDtos.*;

import com.oroptima.backend.entity.ExperimentStatus;
import com.oroptima.backend.entity.ProblemDataset;
import com.oroptima.backend.entity.SchedulingExperiment;

import com.oroptima.backend.repository.ProblemDatasetRepository;
import com.oroptima.backend.repository.SchedulingExperimentRepository;

import org.springframework.data.domain.PageRequest;
import org.springframework.http.HttpStatus;

import org.springframework.stereotype.Service;
import org.springframework.transaction.annotation.Transactional;
import org.springframework.web.server.ResponseStatusException;

import java.math.BigDecimal;
import java.math.RoundingMode;

import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Objects;
import java.util.Set;

@Service
@Transactional(readOnly = true)
public class ExperimentHistoryService {

    private static final Set<String> ALGORITHMS =
            Set.of(
                    "fifo",
                    "spt",
                    "priority",
                    "greedy",
                    "sa",
                    "ga",
                    "ga-ls",
                    "robust-sa",
                    "cp-sat"
            );

    private final ProblemDatasetRepository datasetRepository;

    private final SchedulingExperimentRepository experimentRepository;

    private final ObjectMapper mapper;

    public ExperimentHistoryService(
            ProblemDatasetRepository datasetRepository,

            SchedulingExperimentRepository experimentRepository,

            ObjectMapper mapper
    ) {

        this.datasetRepository = datasetRepository;

        this.experimentRepository = experimentRepository;

        this.mapper = mapper;
    }

    // 1. 데이터셋 목록 조회
    public PageResponse<DatasetSummary> datasets(
            String problemId,

            int page,

            int size
    ) {

        validateProblemId(problemId);

        return PageResponse.from(

                datasetRepository.search(
                        problemId,

                        pagination(page, size)
                )
        );
    }

    // 2. 데이터셋 상세 조회
    public DatasetDetail dataset(Long id) {

        ProblemDataset dataset =
                datasetRepository.findById(id)

                        .orElseThrow(
                                () -> new ResponseStatusException(
                                        HttpStatus.NOT_FOUND,

                                        "Dataset not found: " + id
                                )
                        );

        return new DatasetDetail(
                dataset.getId(),

                dataset.getProblemId(),

                dataset.getCreatedAt(),

                parseJson(
                        dataset.getProblemJson()
                )
        );
    }

    // 3. 실험 목록 조회
    public PageResponse<ExperimentSummary> experiments(
            String algorithm,

            ExperimentStatus status,

            String problemId,

            Long datasetId,

            int page,

            int size
    ) {

        if (algorithm != null
                && !ALGORITHMS.contains(algorithm)) {

            throw new IllegalArgumentException(
                    "Unsupported algorithm"
            );
        }

        if (datasetId != null && datasetId <= 0) {

            throw new IllegalArgumentException(
                    "Invalid dataset ID"
            );
        }

        validateProblemId(problemId);

        return PageResponse.from(

                experimentRepository.search(
                        algorithm,

                        status,

                        problemId,

                        datasetId,

                        pagination(page, size)
                )
        );
    }

    // 4. 실험 상세 조회
    public ExperimentDetail experiment(Long id) {

        SchedulingExperiment experiment =
                findExperiment(id);

        ExperimentSummary summary =
                new ExperimentSummary(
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

                        experiment.getCompletedAt()
                );

        return new ExperimentDetail(
                summary,

                parseJson(
                        experiment.getParametersJson()
                ),

                parseJson(
                        experiment.getResultJson()
                ),

                experiment.getErrorMessage()
        );
    }

    // 5. 알고리즘 비교
    public ComparisonResponse compare(
            List<Long> jobIds
    ) {

        validateComparisonIds(jobIds);

        List<Candidate> candidates =
                new ArrayList<>();

        JsonNode referenceDocument = null;

        String problemId = null;

        for (Long jobId : jobIds) {

            SchedulingExperiment experiment =
                    findExperiment(jobId);

            if (experiment.getStatus()
                    != ExperimentStatus.COMPLETED) {

                throw new ResponseStatusException(
                        HttpStatus.CONFLICT,

                        "Job is not completed: " + jobId
                );
            }

            JsonNode document = parseJson(
                    experiment.getDataset()
                            .getProblemJson()
            );

            if (document == null
                    || !document.isObject()) {

                throw new IllegalStateException(
                        "Invalid stored problem document"
                );
            }

            // 동일한 데이터셋인지 검사한다.
            if (referenceDocument == null) {

                referenceDocument = document;

                problemId = experiment
                        .getDataset()
                        .getProblemId();

            } else if (

                    !referenceDocument.equals(document)

            ) {

                throw new IllegalArgumentException(
                        "Experiments have different problem data"
                );
            }

            JsonNode result =
                    parseJson(
                            experiment.getResultJson()
                    );

            if (result == null
                    || !result.isObject()) {

                throw new IllegalStateException(
                        "Invalid experiment result"
                );
            }

            boolean hasSolution =
                    result.path("hasSolution")
                            .asBoolean(false);

            boolean verified =
                    result.path("verified")
                            .asBoolean(false);

            String solverStatus =
                    result.path("status")
                            .asText("UNKNOWN");

            BigDecimal objective = null;

            // 모든 알고리즘의 확정적 비용을 비교한다.
            if (hasSolution
                    && verified
                    && result.path("objective").isNumber()) {

                objective =
                        result.path("objective")
                                .decimalValue();
            }

            boolean provenOptimal =

                    objective != null

                    && "cp-sat".equals(
                            experiment.getAlgorithm()
                    )

                    && "OPTIMAL".equals(solverStatus)

                    && result.path("provenOptimal")
                            .asBoolean(false);

            candidates.add(
                    new Candidate(
                            experiment,

                            parseJson(
                                    experiment.getParametersJson()
                            ),

                            result,

                            solverStatus,

                            hasSolution,

                            verified,

                            provenOptimal,

                            objective
                    )
            );
        }

        // 6. 관측된 최선의 목적함수 값
        BigDecimal bestObserved =
                candidates.stream()

                        .map(Candidate::objective)

                        .filter(Objects::nonNull)

                        .min(BigDecimal::compareTo)

                        .orElse(null);

        // 7. 최적성이 증명된 CP-SAT 목적함수
        BigDecimal provenOptimal =
                candidates.stream()

                        .filter(Candidate::provenOptimal)

                        .map(Candidate::objective)

                        .min(BigDecimal::compareTo)

                        .orElse(null);

        // 8. 알고리즘별 비교 결과 생성
        List<ComparisonRow> rows =
                new ArrayList<>();

        for (Candidate candidate : candidates) {

            SchedulingExperiment experiment =
                    candidate.experiment();

            rows.add(
                    new ComparisonRow(
                            experiment.getId(),

                            experiment.getDataset().getId(),

                            experiment.getAlgorithm(),

                            experiment.getSeed(),

                            candidate.parameters(),

                            candidate.solverStatus(),

                            candidate.hasSolution(),

                            candidate.verified(),

                            candidate.provenOptimal(),

                            candidate.objective(),

                            experiment.getRuntimeMillis(),

                            gap(
                                    candidate.objective(),
                                    bestObserved
                            ),

                            gap(
                                    candidate.objective(),
                                    provenOptimal
                            ),

                            candidate.result().get("metrics")
                    )
            );
        }

        return new ComparisonResponse(
                problemId,

                bestObserved,

                provenOptimal,

                rows
        );
    }

    // 상대적인 목적함수 차이 계산
    private BigDecimal gap(
            BigDecimal objective,

            BigDecimal reference
    ) {

        if (objective == null
                || reference == null
                || reference.signum() <= 0) {

            return null;
        }

        return objective.subtract(reference)

                .multiply(
                        BigDecimal.valueOf(100)
                )

                .divide(
                        reference,
                        4,
                        RoundingMode.HALF_UP
                );
    }

    private SchedulingExperiment findExperiment(
            Long id
    ) {

        return experimentRepository

                .findById(id)

                .orElseThrow(
                        () -> new ResponseStatusException(
                                HttpStatus.NOT_FOUND,

                                "Experiment not found: " + id
                        )
                );
    }

    private PageRequest pagination(
            int page,

            int size
    ) {

        if (page < 0
                || page > 100000
                || size < 1
                || size > 100) {

            throw new IllegalArgumentException(
                    "Invalid pagination parameters"
            );
        }

        return PageRequest.of(page, size);
    }

    private void validateProblemId(
            String problemId
    ) {

        if (problemId != null

                && (problemId.isBlank()
                || problemId.length() > 255)) {

            throw new IllegalArgumentException(
                    "Invalid problem ID"
            );
        }
    }

    private void validateComparisonIds(
            List<Long> jobIds
    ) {

        if (jobIds == null
                || jobIds.size() < 2
                || jobIds.size() > 20) {

            throw new IllegalArgumentException(
                    "Select between 2 and 20 experiments"
            );
        }

        Set<Long> seen =
                new HashSet<>();

        for (Long id : jobIds) {

            if (id == null
                    || id <= 0
                    || !seen.add(id)) {

                throw new IllegalArgumentException(
                        "Invalid or duplicate experiment ID"
                );
            }
        }
    }

    private JsonNode parseJson(String value) {

        if (value == null) {

            return null;
        }

        try {

            return mapper.readTree(value);

        } catch (JsonProcessingException exception) {

            throw new IllegalStateException(
                    "Invalid stored JSON",

                    exception
            );
        }
    }

    private record Candidate(

            SchedulingExperiment experiment,

            JsonNode parameters,

            JsonNode result,

            String solverStatus,

            boolean hasSolution,

            boolean verified,

            boolean provenOptimal,

            BigDecimal objective

    ) {
    }
}