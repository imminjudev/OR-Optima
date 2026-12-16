package com.oroptima.backend.repository;

import com.oroptima.backend.entity.ProblemDataset;

import org.springframework.data.jpa.repository.JpaRepository;

import java.util.List;

public interface ProblemDatasetRepository
        extends JpaRepository<ProblemDataset, Long> {

    List<ProblemDataset> findByProblemIdOrderByIdDesc(
            String problemId
    );
}