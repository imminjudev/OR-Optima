package com.oroptima.backend.entity;

import jakarta.persistence.*;

import java.math.BigDecimal;
import java.time.Instant;

@Entity
@Table(
        name = "scheduling_experiments",
        indexes = {
                @Index(
                        name = "idx_experiment_algorithm_status",
                        columnList = "algorithm, status"
                )
        }
)
public class SchedulingExperiment {

    @Id
    @GeneratedValue(strategy = GenerationType.IDENTITY)
    private Long id;

    @ManyToOne(
            fetch = FetchType.LAZY,
            optional = false
    )
    @JoinColumn(name = "dataset_id", nullable = false)
    private ProblemDataset dataset;

    @Column(nullable = false, length = 32)
    private String algorithm;

    @Enumerated(EnumType.STRING)
    @Column(nullable = false, length = 32)
    private ExperimentStatus status;

    @Column(nullable = false)
    private long seed;

    @Lob
    @Column(nullable = false, columnDefinition = "LONGTEXT")
    private String parametersJson;

    @Column(precision = 38, scale = 12)
    private BigDecimal objectiveValue;

    @Column
    private Double runtimeMillis;

    @Lob
    @Column(columnDefinition = "LONGTEXT")
    private String resultJson;

    @Lob
    @Column(columnDefinition = "LONGTEXT")
    private String errorMessage;

    @Column(nullable = false, updatable = false)
    private Instant createdAt;

    private Instant startedAt;

    private Instant completedAt;

    @Version
    private Long version;

    protected SchedulingExperiment() {
    }

    public SchedulingExperiment(
            ProblemDataset dataset,
            String algorithm,
            long seed,
            String parametersJson
    ) {

        this.dataset = dataset;
        this.algorithm = algorithm;
        this.seed = seed;
        this.parametersJson = parametersJson;

        this.status = ExperimentStatus.PENDING;
        this.createdAt = Instant.now();
    }

    public void markRunning() {

        if (status != ExperimentStatus.PENDING) {

            throw new IllegalStateException(
                    "Only pending experiments can start."
            );
        }

        this.status = ExperimentStatus.RUNNING;
        this.startedAt = Instant.now();
    }

    public void complete(
            BigDecimal objectiveValue,
            double runtimeMillis,
            String resultJson
    ) {

        if (status != ExperimentStatus.RUNNING) {

            throw new IllegalStateException(
                    "Only running experiments can complete."
            );
        }

        if (!Double.isFinite(runtimeMillis)
                || runtimeMillis < 0) {

            throw new IllegalArgumentException(
                    "Invalid runtime."
            );
        }

        if (resultJson == null || resultJson.isBlank()) {

            throw new IllegalArgumentException(
                    "Result JSON is required."
            );
        }

        this.objectiveValue = objectiveValue;
        this.runtimeMillis = runtimeMillis;
        this.resultJson = resultJson;

        this.status = ExperimentStatus.COMPLETED;
        this.completedAt = Instant.now();
    }

    public void fail(String errorMessage) {

        if (status != ExperimentStatus.PENDING
                && status != ExperimentStatus.RUNNING) {

            throw new IllegalStateException(
                    "Experiment is already finished."
            );
        }

        this.status = ExperimentStatus.FAILED;
        this.errorMessage = errorMessage;
        this.completedAt = Instant.now();
    }

    public Long getId() {
        return id;
    }

    public ProblemDataset getDataset() {
        return dataset;
    }

    public String getAlgorithm() {
        return algorithm;
    }

    public ExperimentStatus getStatus() {
        return status;
    }

    public long getSeed() {
        return seed;
    }

    public String getParametersJson() {
        return parametersJson;
    }

    public BigDecimal getObjectiveValue() {
        return objectiveValue;
    }

    public Double getRuntimeMillis() {
        return runtimeMillis;
    }

    public String getResultJson() {
        return resultJson;
    }

    public String getErrorMessage() {
        return errorMessage;
    }

    public Instant getCreatedAt() {
        return createdAt;
    }

    public Instant getStartedAt() {
        return startedAt;
    }

    public Instant getCompletedAt() {
        return completedAt;
    }

    public Long getVersion() {
        return version;
    }
}