package com.oroptima.backend.repository;

import com.oroptima.backend.dto.DatasetSummary;
import com.oroptima.backend.entity.ProblemDataset;

import org.springframework.data.domain.Page;
import org.springframework.data.domain.Pageable;

import org.springframework.data.jpa.repository.JpaRepository;
import org.springframework.data.jpa.repository.Query;

import org.springframework.data.repository.query.Param;

import java.util.List;

public interface ProblemDatasetRepository
        extends JpaRepository<ProblemDataset, Long> {

    List<ProblemDataset> findByProblemIdOrderByIdDesc(
            String problemId
    );

    // 데이터셋 목록 검색
    @Query(

        value = """
            SELECT new com.oroptima.backend.dto.DatasetSummary(
                d.id,
                d.problemId,
                d.createdAt
            )
            FROM ProblemDataset d
            WHERE (
                :problemId IS NULL
                OR d.problemId = :problemId
            )
            ORDER BY d.id DESC
            """,

        countQuery = """
            SELECT COUNT(d)
            FROM ProblemDataset d
            WHERE (
                :problemId IS NULL
                OR d.problemId = :problemId
            )
            """
    )
    Page<DatasetSummary> search(
            @Param("problemId") String problemId,

            Pageable pageable
    );
}