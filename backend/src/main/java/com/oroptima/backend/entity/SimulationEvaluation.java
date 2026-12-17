package com.oroptima.backend.entity;

import jakarta.persistence.*;

import java.time.Instant;

@Entity
@Table(
        name = "simulation_evaluations",

        indexes = {
                @Index(
                        name = "idx_simulation_experiment",
                        columnList = "experiment_id"
                )
        }
)
public class SimulationEvaluation {

    @Id
    @GeneratedValue(strategy = GenerationType.IDENTITY)
    private Long id;

    @ManyToOne(
            fetch = FetchType.LAZY,
            optional = false
    )
    @JoinColumn(
            name = "experiment_id",
            nullable = false,
            updatable = false
    )
    private SchedulingExperiment experiment;

    @Column(nullable = false, updatable = false)
    private int trials;

    @Column(nullable = false, updatable = false)
    private long seed;

    @Column(nullable = false, updatable = false)
    private double meanObjective;

    @Column(nullable = false, updatable = false)
    private double p95Objective;

    @Column(nullable = false, updatable = false)
    private double cancellationProbability;

    @Lob
    @Column(
            nullable = false,
            updatable = false,
            columnDefinition = "LONGTEXT"
    )
    private String resultJson;

    @Column(nullable = false, updatable = false)
    private Instant createdAt;

    protected SimulationEvaluation() {
    }

    public SimulationEvaluation(

            SchedulingExperiment experiment,

            int trials,

            long seed,

            double meanObjective,

            double p95Objective,

            double cancellationProbability,

            String resultJson
    ) {

        this.experiment = experiment;

        this.trials = trials;

        this.seed = seed;

        this.meanObjective = meanObjective;

        this.p95Objective = p95Objective;

        this.cancellationProbability =
                cancellationProbability;

        this.resultJson = resultJson;

        this.createdAt = Instant.now();
    }

    public Long getId() {
        return id;
    }

    public SchedulingExperiment getExperiment() {
        return experiment;
    }

    public int getTrials() {
        return trials;
    }

    public long getSeed() {
        return seed;
    }

    public double getMeanObjective() {
        return meanObjective;
    }

    public double getP95Objective() {
        return p95Objective;
    }

    public double getCancellationProbability() {
        return cancellationProbability;
    }

    public String getResultJson() {
        return resultJson;
    }

    public Instant getCreatedAt() {
        return createdAt;
    }
}