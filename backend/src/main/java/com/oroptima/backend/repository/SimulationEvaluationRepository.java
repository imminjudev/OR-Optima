package com.oroptima.backend.repository;

import com.oroptima.backend.entity.SimulationEvaluation;

import org.springframework.data.domain.Page;
import org.springframework.data.domain.Pageable;

import org.springframework.data.jpa.repository.JpaRepository;
import org.springframework.data.jpa.repository.Query;

import org.springframework.data.repository.query.Param;

import org.springframework.transaction.annotation.Transactional;

import java.time.Instant;

public interface SimulationEvaluationRepository
        extends JpaRepository<SimulationEvaluation, Long> {

    interface Summary {

        Long getId();

        Long getExperimentId();

        Integer getTrials();

        Long getSeed();

        Double getMeanObjective();

        Double getP95Objective();

        Double getCancellationProbability();

        Instant getCreatedAt();
    }

    @Query(

        value = """
            SELECT
                s.id AS id,
                s.experiment.id AS experimentId,
                s.trials AS trials,
                s.seed AS seed,
                s.meanObjective AS meanObjective,
                s.p95Objective AS p95Objective,
                s.cancellationProbability AS cancellationProbability,
                s.createdAt AS createdAt
            FROM SimulationEvaluation s
            WHERE s.experiment.id = :experimentId
            ORDER BY s.id DESC
            """,

        countQuery = """
            SELECT COUNT(s)
            FROM SimulationEvaluation s
            WHERE s.experiment.id = :experimentId
            """
    )
    Page<Summary> findSummaries(

            @Param("experimentId")
            Long experimentId,

            Pageable pageable
    );

    @Transactional
    void deleteByExperiment_Id(Long experimentId);
}