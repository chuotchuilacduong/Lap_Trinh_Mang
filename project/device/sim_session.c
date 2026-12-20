#include "sim_session.h"
#include "atomic_file.h"
#include "device_settings.h"

#include <errno.h>
#include <limits.h>
#include <math.h>
#include <string.h>

typedef struct {
    long next_record, last_record_at, manual_until, last_auto;
    Environment last_reading;
    double total_water, total_fert, energy_wh;
    int light_state;
} DeviceRuntime;

typedef struct {
    const Device *devices;
    int count;
} SessionData;

static void session_path(const Device *devices, int count, char *path, size_t size){
    const char *first = devices[0].id;
    for (int i = 1; i < count; i++)
        if (strcmp(devices[i].id, first) < 0) first = devices[i].id;
    snprintf(path, size, "state/%s.session", first);
}

static int write_session(FILE *f, const void *data){
    const SessionData *session = data;
    if (fprintf(f, "GARDEN_SESSION 1 %d %ld %d\n%.17g %.17g %.17g %.17g\n",
                session->count, g_sim_min, g_start_tod, g_env.humidity, g_env.n, g_env.p, g_env.k) < 0)
        return -1;
    for (int i = 0; i < session->count; i++) {
        const Device *d = &session->devices[i];
        const Environment *reading = &d->last_reading;
        if (fprintf(f, "%s %s %ld %ld %ld %ld %d %.17g %.17g %.17g %.17g %.17g %.17g %.17g\n",
                    d->id, dev_type_name(d->type), d->next_record, d->last_record_at, d->manual_until,
                    d->last_auto, d->light_state, reading->humidity, reading->n, reading->p, reading->k,
                    d->total_water, d->total_fert, d->energy_wh) < 0) return -1;
    }
    return 0;
}

int sim_session_save(const Device *devices, int count){
    char path[128];
    session_path(devices, count, path, sizeof(path));
    SessionData data = { devices, count };
    return atomic_write_file(path, write_session, &data);
}

static int environment_valid(const Environment *env){
    return env->humidity >= 0 && env->humidity <= 100 &&
           env->n >= 0 && env->n <= 1000 && env->p >= 0 && env->p <= 1000 && env->k >= 0 && env->k <= 1000;
}

static int runtime_valid(const DeviceRuntime *r, long minute){
    return r->next_record >= 0 && r->next_record <= minute + 1440 &&
           r->last_record_at >= -1 && r->last_record_at <= minute &&
           r->last_auto >= -AUTO_COOLDOWN && r->last_auto <= minute &&
           r->manual_until >= 0 && r->manual_until <= minute + 1440 &&
           (r->light_state == 0 || r->light_state == 1) && environment_valid(&r->last_reading) &&
           isfinite(r->total_water) && r->total_water >= 0 && isfinite(r->total_fert) && r->total_fert >= 0 &&
           isfinite(r->energy_wh) && r->energy_wh >= 0;
}

static void restore_device(Device *d, const DeviceRuntime *r){
    d->next_record = r->next_record;
    d->last_record_at = r->last_record_at;
    d->last_reading = r->last_reading;
    d->manual_until = r->manual_until;
    d->last_auto = r->last_auto;
    d->light_state = d->power && r->light_state;
    d->total_water = r->total_water;
    d->total_fert = r->total_fert;
    d->energy_wh = r->energy_wh;
}

static int read_session(FILE *f, Device *devices, int count){
    int version, saved_count, start;
    long minute;
    Environment env;
    if (fscanf(f, "GARDEN_SESSION %d %d %ld %d", &version, &saved_count, &minute, &start) != 4 ||
        version != 1 || saved_count < 1 || minute < 0 || minute > LONG_MAX / 2 ||
        minute > (INT_MAX - 2LL) * 1440 || start < 0 || start >= 1440 ||
        fscanf(f, "%lf %lf %lf %lf", &env.humidity, &env.n, &env.p, &env.k) != 4 || !environment_valid(&env))
        return -1;
    if (saved_count != count) return 1;

    DeviceRuntime records[count];
    int seen[count];
    memset(seen, 0, sizeof(seen));
    for (int i = 0; i < count; i++) {
        char id[32], type[16];
        DeviceRuntime row;
        if (fscanf(f, "%31s %15s %ld %ld %ld %ld %d %lf %lf %lf %lf %lf %lf %lf",
                   id, type, &row.next_record, &row.last_record_at, &row.manual_until, &row.last_auto,
                   &row.light_state, &row.last_reading.humidity, &row.last_reading.n, &row.last_reading.p,
                   &row.last_reading.k, &row.total_water, &row.total_fert, &row.energy_wh) != 14 ||
            !runtime_valid(&row, minute)) return -1;
        int index = 0;
        while (index < count && strcmp(devices[index].id, id) != 0) index++;
        if (index == count || strcmp(dev_type_name(devices[index].type), type) != 0) return 1;
        if (seen[index]) return -1;
        seen[index] = 1;
        records[index] = row;
    }
    char trailing;
    if (fscanf(f, " %c", &trailing) != EOF || ferror(f)) return -1;
    g_sim_min = minute;
    g_start_tod = start;
    g_env = env;
    for (int i = 0; i < count; i++) restore_device(&devices[i], &records[i]);
    return 0;
}

int sim_session_load(Device *devices, int count){
    char path[128];
    session_path(devices, count, path, sizeof(path));
    FILE *f = fopen(path, "r");
    if (f == NULL) return errno == ENOENT ? 1 : -1;
    int result = read_session(f, devices, count);
    int failed = ferror(f);
    if (fclose(f) < 0 || failed) return -1;
    if (result < 0) errno = EINVAL;
    return result;
}
