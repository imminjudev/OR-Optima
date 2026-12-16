package com.oroptima.backend.repository;

import com.oroptima.backend.entity.ExperimentStatus;
import com.oroptima.backend.entity.ProblemDataset;
import com.oroptima.backend.entity.SchedulingExperiment;

import org.junit.jupiter.api.Test;

import org.springframework.beans.factory.annotation.Autowired;
import org.springframework.boot.test.autoconfigure.jdbc.AutoConfigureTestDatabase;
import org.springframework.boot.test.autoconfigure.orm.jpa.DataJpaTest;
import org.springframework.boot.test.autoconfigure.orm.jpa.TestEntityManager;
import org.springframework.test.context.ActiveProfiles;

import static org.assertj.core.api.Assertions.assertThat;
import static org.assertj.core.api.Assertions.assertThatThrownBy;

@DataJpaTest
@ActiveProfiles("test")
@AutoConfigureTestDatabase(
        replace = AutoConfigureTestDatabase.Replace.NONE
)
class RepositoryIntegrationTest {

    @Autowired
    private ProblemDatasetRepository datasetRepository;

    @Autowired
    private SchedulingExperimentRepository experimentRepository;

    @Autowired
    private TestEntityManager entityManager;

    // Test 01: 문제 데이터 저장 및 조회
    @Test
    void saveAndFindDataset() {

        String problemJson = """
                {
                    "schemaVersion": 1,
                    "problem": {
                        "id": "TEST-PROBLEM-001"
                    }
                }
                """;

        ProblemDataset saved =
                datasetRepository.saveAndFlush(
                        new ProblemDataset(
                                "TEST-PROBLEM-001",
                                problemJson
                        )
                );

        Long id = saved.getId();

        entityManager.clear();

        ProblemDataset found =
                datasetRepository.findById(id)
                        .orElseThrow();

        assertThat(found.getId()).isNotNull();

        assertThat(found.getProblemId())
                .isEqualTo("TEST-PROBLEM-001");

        assertThat(found.getProblemJson())
                .isEqualTo(problemJson);

        assertThat(found.getCreatedAt())
                .isNotNull();
    }

    // Test 02: 실험 생성 및 상태 확인
    @Test
    void createExperiment() {

        ProblemDataset dataset = createDataset();

        SchedulingExperiment experiment =
                new SchedulingExperiment(
                        dataset,
                        "sa",
                        42L,
                        "{\"budget\":200}"
                );

        experimentRepository.saveAndFlush(experiment);

        Long id = experiment.getId();

        entityManager.clear();

        SchedulingExperiment found =
                experimentRepository.findById(id)
                        .orElseThrow();

        assertThat(found.getStatus())
                .isEqualTo(ExperimentStatus.PENDING);

        assertThat(found.getAlgorithm())
                .isEqualTo("sa");

        assertThat(found.getSeed())
                .isEqualTo(42L);
    }

    // Test 03: 실험 완료 및 결과 저장
    @Test
    void completeExperiment() {

        ProblemDataset dataset = createDataset();

        SchedulingExperiment experiment =
                new SchedulingExperiment(
                        dataset,
                        "ga",
                        42L,
                        "{\"budget\":500}"
                );

        experimentRepository.saveAndFlush(experiment);

        experiment.markRunning();

        experiment.complete(
                new java.math.BigDecimal("5270.125"),
                125.5,
                "{\"objective\":5270.125}"
        );

        experimentRepository.saveAndFlush(experiment);

        Long id = experiment.getId();

        entityManager.clear();

        SchedulingExperiment found =
                experimentRepository.findById(id)
                        .orElseThrow();

        assertThat(found.getStatus())
                .isEqualTo(ExperimentStatus.COMPLETED);

        assertThat(found.getObjectiveValue())
                .isEqualByComparingTo("5270.125");

        assertThat(found.getRuntimeMillis())
                .isEqualTo(125.5);

        assertThat(found.getResultJson())
                .isEqualTo("{\"objective\":5270.125}");

        assertThat(found.getStartedAt())
                .isNotNull();

        assertThat(found.getCompletedAt())
                .isNotNull();
    }

    // Test 04: 문제별 실험 조회
    @Test
    void findExperimentsByDataset() {

        ProblemDataset dataset = createDataset();

        experimentRepository.save(
                new SchedulingExperiment(
                        dataset,
                        "fifo",
                        42L,
                        "{}"
                )
        );

        experimentRepository.saveAndFlush(
                new SchedulingExperiment(
                        dataset,
                        "sa",
                        42L,
                        "{\"budget\":200}"
                )
        );

        Long datasetId = dataset.getId();

        entityManager.clear();

        var experiments =
                experimentRepository
                        .findByDataset_IdOrderByIdDesc(
                                datasetId
                        );

        assertThat(experiments)
                .hasSize(2);

        assertThat(experiments)
                .extracting(
                        SchedulingExperiment::getAlgorithm
                )
                .containsExactlyInAnyOrder(
                        "fifo",
                        "sa"
                );
    }

    // Test 05: 실행 실패 상태 저장
    @Test
    void failExperiment() {

        ProblemDataset dataset = createDataset();

        SchedulingExperiment experiment =
                new SchedulingExperiment(
                        dataset,
                        "cp-sat",
                        42L,
                        "{}"
                );

        experiment.markRunning();

        experiment.fail("Solver process failed.");

        experimentRepository.saveAndFlush(experiment);

        Long id = experiment.getId();

        entityManager.clear();

        SchedulingExperiment found =
                experimentRepository.findById(id)
                        .orElseThrow();

        assertThat(found.getStatus())
                .isEqualTo(ExperimentStatus.FAILED);

        assertThat(found.getErrorMessage())
                .isEqualTo("Solver process failed.");

        assertThat(found.getCompletedAt())
                .isNotNull();
    }

    // Test 06: 잘못된 상태 전이 방지
    @Test
    void preventInvalidStatusTransition() {

        ProblemDataset dataset = createDataset();

        SchedulingExperiment experiment =
                new SchedulingExperiment(
                        dataset,
                        "sa",
                        42L,
                        "{}"
                );

        assertThatThrownBy(
                () -> experiment.complete(
                        new java.math.BigDecimal("100"),
                        20.0,
                        "{}"
                )
        ).isInstanceOf(IllegalStateException.class);

        experiment.markRunning();

        experiment.complete(
                new java.math.BigDecimal("100"),
                20.0,
                "{}"
        );

        assertThatThrownBy(experiment::markRunning)
                .isInstanceOf(IllegalStateException.class);
    }

    private ProblemDataset createDataset() {

        return datasetRepository.saveAndFlush(
                new ProblemDataset(
                        "TEST-DATASET",
                        "{\"schemaVersion\":1}"
                )
        );
    }
}