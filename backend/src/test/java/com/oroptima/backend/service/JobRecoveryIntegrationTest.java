package com.oroptima.backend.service;

import com.oroptima.backend.entity.ExperimentStatus;
import com.oroptima.backend.entity.ProblemDataset;
import com.oroptima.backend.entity.SchedulingExperiment;

import com.oroptima.backend.repository.ProblemDatasetRepository;
import com.oroptima.backend.repository.SchedulingExperimentRepository;

import jakarta.persistence.EntityManager;

import org.junit.jupiter.api.Test;

import org.springframework.beans.factory.annotation.Autowired;
import org.springframework.boot.test.context.SpringBootTest;

import org.springframework.test.context.ActiveProfiles;
import org.springframework.transaction.annotation.Transactional;

import java.math.BigDecimal;

import static org.assertj.core.api.Assertions.assertThat;

@SpringBootTest
@ActiveProfiles("test")
@Transactional
class JobRecoveryIntegrationTest {

    @Autowired
    private JobPersistenceService persistenceService;

    @Autowired
    private ProblemDatasetRepository datasetRepository;

    @Autowired
    private SchedulingExperimentRepository experimentRepository;

    @Autowired
    private EntityManager entityManager;

    @Test
    void recoverInterruptedJobs() {

        ProblemDataset dataset =
                datasetRepository.saveAndFlush(

                        new ProblemDataset(

                                "RECOVERY-TEST",

                                """
                                {
                                    "schemaVersion": 1,
                                    "problem": {
                                        "id": "RECOVERY-TEST"
                                    }
                                }
                                """
                        )
                );

        SchedulingExperiment pending =
                new SchedulingExperiment(

                        dataset,

                        "fifo",

                        42L,

                        "{}"
                );

        SchedulingExperiment running =
                new SchedulingExperiment(

                        dataset,

                        "sa",

                        42L,

                        "{}"
                );

        running.markRunning();

        SchedulingExperiment completed =
                new SchedulingExperiment(

                        dataset,

                        "ga",

                        42L,

                        "{}"
                );

        completed.markRunning();

        completed.complete(

                BigDecimal.TEN,

                1.0,

                "{\"objective\":10}"
        );

        experimentRepository.saveAndFlush(pending);

        experimentRepository.saveAndFlush(running);

        experimentRepository.saveAndFlush(completed);

        Long pendingId = pending.getId();

        Long runningId = running.getId();

        Long completedId = completed.getId();

        persistenceService.recoverInterruptedJobs();

        entityManager.flush();

        entityManager.clear();

        assertThat(

                experimentRepository.findById(
                        pendingId
                ).orElseThrow().getStatus()

        ).isEqualTo(
                ExperimentStatus.FAILED
        );

        assertThat(

                experimentRepository.findById(
                        runningId
                ).orElseThrow().getStatus()

        ).isEqualTo(
                ExperimentStatus.FAILED
        );

        assertThat(

                experimentRepository.findById(
                        completedId
                ).orElseThrow().getStatus()

        ).isEqualTo(
                ExperimentStatus.COMPLETED
        );
    }
}