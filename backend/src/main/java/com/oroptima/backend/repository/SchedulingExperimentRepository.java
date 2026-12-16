package com.oroptima.backend.repository;

import com.oroptima.backend.dto.ExperimentSummary;

import com.oroptima.backend.entity.ExperimentStatus;
import com.oroptima.backend.entity.SchedulingExperiment;

import org.springframework.data.domain.Page;
import org.springframework.data.domain.Pageable;

import org.springframework.data.jpa.repository.JpaRepository;
import org.springframework.data.jpa.repository.Query;

import org.springframework.data.repository.query.Param;

import java.util.List;

public interface SchedulingExperimentRepository
        extends JpaRepository<SchedulingExperiment, Long> {

    List<SchedulingExperiment>
    findByDataset_IdOrderByIdDesc(Long datasetId);

    List<SchedulingExperiment>
    findByAlgorithmOrderByIdDesc(String algorithm);

    List<SchedulingExperiment>
    findByStatusOrderByIdDesc(ExperimentStatus status);

    long countByStatus(ExperimentStatus status);

    // 조건별 실험 이력 검색
    @Query(

        value = """
            SELECT new com.oroptima.backend.dto.ExperimentSummary(
                e.id,
                d.id,
                d.problemId,
                e.algorithm,
                e.status,
                e.seed,
                e.objectiveValue,
                e.runtimeMillis,
                e.createdAt,
                e.startedAt,
                e.completedAt
            )
            FROM SchedulingExperiment e
            JOIN e.dataset d
            WHERE (
                :algorithm IS NULL
                OR e.algorithm = :algorithm
            )
            AND (
                :status IS NULL
                OR e.status = :status
            )
            AND (
                :problemId IS NULL
                OR d.problemId = :problemId
            )
            AND (
                :datasetId IS NULL
                OR d.id = :datasetId
            )
            ORDER BY e.id DESC
            """,

        countQuery = """
            SELECT COUNT(e)
            FROM SchedulingExperiment e
            JOIN e.dataset d
            WHERE (
                :algorithm IS NULL
                OR e.algorithm = :algorithm
            )
            AND (
                :status IS NULL
                OR e.status = :status
            )
            AND (
                :problemId IS NULL
                OR d.problemId = :problemId
            )
            AND (
                :datasetId IS NULL
                OR d.id = :datasetId
            )
            """
    )
    Page<ExperimentSummary> search(

            @Param("algorithm")
            String algorithm,

            @Param("status")
            ExperimentStatus status,

            @Param("problemId")
            String problemId,

            @Param("datasetId")
            Long datasetId,

            Pageable pageable
    );
}