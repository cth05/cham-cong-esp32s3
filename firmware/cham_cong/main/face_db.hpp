#pragma once
#include "esp_err.h"

// Face samples grouped by person name, kept in PSRAM and saved to flash. Only feature vectors are stored, never images.
class FaceDb {
public:
    static constexpr int FEAT_LEN = 512;
    static constexpr int NAME_LEN = 32;
    static constexpr int MAX_SAMPLES = 100;
    static constexpr float THRESHOLD = 0.5f;
    static constexpr float MARGIN = 0.05f;

    struct Match {
        const char *name;  // closest person, nullptr when the database is empty
        float sim;
        float second_sim;  // best score among the other people
        bool accepted() const { return name && sim >= THRESHOLD && sim - second_sim >= MARGIN; }
    };

    esp_err_t load(const char *path);
    Match match(const float *feat) const;
    esp_err_t replace_person(const char *name, const float (*feats)[FEAT_LEN], int n);
    esp_err_t remove_person(const char *name);
    esp_err_t clear();
    int count() const { return m_count; }
    const char *name_at(int i) const { return m_samples[i].name; }

    static float similarity(const float *a, const float *b);

private:
    struct Sample {
        char name[NAME_LEN];
        float feat[FEAT_LEN];
    };

    void drop(const char *name);
    esp_err_t save() const;

    const char *m_path = nullptr;
    Sample *m_samples = nullptr;
    int m_count = 0;
};
