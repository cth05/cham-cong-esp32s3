#include "face_db.hpp"
#include "esp_heap_caps.h"
#include <cstdio>
#include <cstring>

static constexpr uint32_t FILE_MAGIC = 0x31424446;  // "FDB1"

esp_err_t FaceDb::load(const char *path)
{
    m_path = path;
    m_samples = (Sample *)heap_caps_calloc(MAX_SAMPLES, sizeof(Sample), MALLOC_CAP_SPIRAM);
    if (!m_samples) {
        return ESP_ERR_NO_MEM;
    }
    FILE *f = fopen(path, "rb");
    if (!f) {
        return ESP_OK;
    }
    uint32_t head[2] = {};
    if (fread(head, sizeof(head), 1, f) == 1 && head[0] == FILE_MAGIC && head[1] <= MAX_SAMPLES &&
        fread(m_samples, sizeof(Sample), head[1], f) == head[1]) {
        m_count = head[1];
    }
    fclose(f);
    return ESP_OK;
}

esp_err_t FaceDb::save() const
{
    FILE *f = fopen(m_path, "wb");
    if (!f) {
        return ESP_FAIL;
    }
    uint32_t head[2] = {FILE_MAGIC, (uint32_t)m_count};
    bool ok = fwrite(head, sizeof(head), 1, f) == 1 && fwrite(m_samples, sizeof(Sample), m_count, f) == (size_t)m_count;
    ok = fclose(f) == 0 && ok;
    return ok ? ESP_OK : ESP_FAIL;
}

float FaceDb::similarity(const float *a, const float *b)
{
    float sum = 0;
    for (int i = 0; i < FEAT_LEN; i++) {
        sum += a[i] * b[i];
    }
    return sum;
}

FaceDb::Match FaceDb::match(const float *feat) const
{
    Match m = {nullptr, 0, 0};
    for (int i = 0; i < m_count; i++) {
        float sim = similarity(feat, m_samples[i].feat);
        const char *name = m_samples[i].name;
        if (m.name && strcmp(name, m.name) == 0) {
            m.sim = sim > m.sim ? sim : m.sim;
        } else if (!m.name || sim > m.sim) {
            m.second_sim = m.name ? m.sim : 0;
            m.sim = sim;
            m.name = name;
        } else if (sim > m.second_sim) {
            m.second_sim = sim;
        }
    }
    return m;
}

void FaceDb::drop(const char *name)
{
    int kept = 0;
    for (int i = 0; i < m_count; i++) {
        if (strcmp(m_samples[i].name, name) != 0) {
            if (kept != i) {
                m_samples[kept] = m_samples[i];
            }
            kept++;
        }
    }
    m_count = kept;
}

esp_err_t FaceDb::replace_person(const char *name, const float (*feats)[FEAT_LEN], int n)
{
    int existing = 0;
    for (int i = 0; i < m_count; i++) {
        existing += strcmp(m_samples[i].name, name) == 0;
    }
    if (m_count - existing + n > MAX_SAMPLES) {
        return ESP_ERR_NO_MEM;
    }
    drop(name);
    for (int i = 0; i < n; i++) {
        Sample &s = m_samples[m_count++];
        strlcpy(s.name, name, NAME_LEN);
        memcpy(s.feat, feats[i], sizeof(s.feat));
    }
    return save();
}

esp_err_t FaceDb::remove_person(const char *name)
{
    drop(name);
    return save();
}

esp_err_t FaceDb::clear()
{
    m_count = 0;
    return save();
}
