package com.oroptima.backend.repository;

import com.oroptima.backend.entity.ExperimentStatus;
import com.oroptima.backend.entity.SchedulingExperiment;

import org.springframework.data.jpa.repository.JpaRepository;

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
}