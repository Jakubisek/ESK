#include "engines/common/save.h"

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char MAGIC[8] = { 'E', 'S', 'K', 'W', 'O', 'R', 'L', 'D' };
static const char PROOF_MAGIC[8] = { 'E', 'S', 'K', 'P', 'R', 'O', 'O', 'F' };

enum { SECTION_END = 0, SECTION_HEADER = 1, SECTION_WORLD = 2, SECTION_PROOF = 3 };


// ---------------------------------------------------------------------------------------------
// writing

/**
    A growing byte buffer; `failed` sticks once memory ran out, so writing can go on unchecked
    and be checked once at the end.
*/
typedef struct {
    uint8_t *bytes;
    size_t len;
    size_t cap;
    bool failed;
} writer_t;

static void put_bytes(writer_t *o, const void *data, size_t len)
{
    if (o->failed) return;
    if (o->len + len > o->cap) {
        size_t cap = o->cap ? o->cap : 256;
        while (cap < o->len + len) cap *= 2;
        uint8_t *grown = realloc(o->bytes, cap);
        if (grown == nullptr) {
            o->failed = true;
            return;
        }
        o->bytes = grown;
        o->cap = cap;
    }
    if (len > 0) memcpy(o->bytes + o->len, data, len);
    o->len += len;
}

static void put_byte(writer_t *o, uint8_t b)
{
    put_bytes(o, &b, 1);
}

static void put_varint(writer_t *o, uint64_t v)
{
    while (v >= 0x80) {
        put_byte(o, (uint8_t)(v | 0x80));
        v >>= 7;
    }
    put_byte(o, (uint8_t)v);
}

static void put_le(writer_t *o, uint64_t v, int bytes)
{
    for (int i = 0; i < bytes; i++) put_byte(o, (uint8_t)(v >> (8 * i)));
}

// a section: its type, the length of its contents, then the contents
static void put_section(writer_t *o, uint8_t type, const writer_t *contents)
{
    if (contents->failed) o->failed = true;
    put_byte(o, type);
    put_varint(o, contents->len);
    put_bytes(o, contents->bytes, contents->len);
}

// FNV-1a, 64 bit
static uint64_t checksum(const uint8_t *bytes, size_t len)
{
    uint64_t h = 0xcbf29ce484222325;
    for (size_t i = 0; i < len; i++) {
        h ^= bytes[i];
        h *= 0x100000001b3;
    }
    return h;
}


// the proof section's contents: the start and the log's tokens (the same in both kinds of files)
static void put_proof(writer_t *proof, const game_t *game)
{
    put_varint(proof, game->start_len);
    put_bytes(proof, game->start, game->start_len);
    put_varint(proof, game->log.count);
    for (size_t i = 0; i < game->log.count; i++) put_varint(proof, game->log.tokens[i]);
}


// the frame around sections: the magic and version before, the end and the checksum after
static bool frame(writer_t *o, const char magic[8], uint32_t version, const writer_t *sections, const uint8_t *types,
                  size_t count, uint8_t **out, size_t *len)
{
    put_bytes(o, magic, 8);
    put_le(o, version, 4);
    for (size_t i = 0; i < count; i++) put_section(o, types[i], &sections[i]);
    put_byte(o, SECTION_END);
    if (!o->failed) put_le(o, checksum(o->bytes, o->len), 8);
    if (o->failed) return false;            // the caller frees what was written
    *out = o->bytes;
    *len = o->len;
    return true;
}


bool game_to_bytes(const game_t *game, uint8_t **out, size_t *len)
{
    writer_t o = { 0 }, header = { 0 }, world = { 0 }, proof = { 0 };
    uint8_t *snapshot = nullptr;
    size_t snapshot_len = 0;
    bool ok = automata_encode(game->automata, &snapshot, &snapshot_len);

    put_varint(&header, GAME_RULES);
    put_varint(&header, AUTOMATA_RULES);
    put_varint(&header, game->state.score);
    for (size_t i = 0; i < UPGRADE_COUNT; i++) put_varint(&header, game->state.levels[i]);
    put_varint(&header, game->log.ticks);
    put_varint(&header, game->log.actions);
    put_varint(&header, game->log.purchases);
    put_varint(&header, game->played_ms);
    put_byte(&header, game->mode);
    put_byte(&header, game->speed);
    put_byte(&header, game->state.won);
    put_bytes(&world, snapshot, snapshot_len);
    put_proof(&proof, game);

    writer_t sections[] = { header, world, proof };
    static const uint8_t TYPES[] = { SECTION_HEADER, SECTION_WORLD, SECTION_PROOF };
    ok = ok && frame(&o, MAGIC, SAVE_VERSION, sections, TYPES, 3, out, len);
    if (!ok) free(o.bytes);
    free(snapshot);
    free(header.bytes);
    free(world.bytes);
    free(proof.bytes);
    return ok;
}


bool game_proof_to_bytes(const game_t *game, uint8_t **out, size_t *len)
{
    writer_t o = { 0 }, header = { 0 }, proof = { 0 };
    put_varint(&header, GAME_RULES);
    put_varint(&header, AUTOMATA_RULES);
    put_byte(&header, game->mode);
    put_proof(&proof, game);
    writer_t sections[] = { header, proof };
    static const uint8_t TYPES[] = { SECTION_HEADER, SECTION_PROOF };
    bool ok = frame(&o, PROOF_MAGIC, PROOF_VERSION, sections, TYPES, 2, out, len);
    if (!ok) free(o.bytes);
    free(header.bytes);
    free(proof.bytes);
    return ok;
}


/*
    The temporary file is written in full and closed before it replaces the file, so the file
    is always either the last good save or the new one.
*/
bool file_write(const char *path, const void *bytes, size_t len)
{
    // the temporary file: a dot before the file's own name, in the same directory
    const char *name = strrchr(path, '/');
    name = name ? name + 1 : path;
    size_t dir_len = (size_t)(name - path);
    char *tmp = malloc(strlen(path) + 6);
    if (tmp == nullptr) return false;
    sprintf(tmp, "%.*s.%s.tmp", (int)dir_len, path, name);

    FILE *f = fopen(tmp, "wb");
    bool written = f != nullptr && fwrite(bytes, 1, len, f) == len;
    if (f != nullptr && fclose(f) != 0) written = false;
    bool replaced = written && rename(tmp, path) == 0;
    if (!replaced) remove(tmp);
    free(tmp);
    return replaced;
}


const char *game_save(const game_t *game, const char *path)
{
    uint8_t *bytes;
    size_t len;
    if (!game_to_bytes(game, &bytes, &len)) return "not enough memory to save";
    bool written = file_write(path, bytes, len);
    free(bytes);
    return written ? nullptr : "failed to write world";
}


const char *game_save_proof(const game_t *game, const char *path)
{
    uint8_t *bytes;
    size_t len;
    if (!game_proof_to_bytes(game, &bytes, &len)) return "not enough memory to export the proof";
    bool written = file_write(path, bytes, len);
    free(bytes);
    return written ? nullptr : "the proof could not be written";
}


// ---------------------------------------------------------------------------------------------
// reading

/**
    Bytes being read; `failed` sticks once anything was out of place.
*/
typedef struct {
    const uint8_t *bytes;
    size_t len;
    size_t at;
    bool failed;
} reader_t;

static uint8_t get_byte(reader_t *in)
{
    if (in->failed || in->at >= in->len) {
        in->failed = true;
        return 0;
    }
    return in->bytes[in->at++];
}

// a varint in its shortest form, at most 64 bits
static uint64_t get_varint(reader_t *in)
{
    uint64_t v = 0;
    for (int shift = 0; shift < 64; shift += 7) {
        uint8_t b = get_byte(in);
        if (in->failed) return 0;
        uint64_t bits = (uint64_t)(b & 0x7f);
        if (shift == 63 && bits > 1) break;     // more than 64 bits
        v |= bits << shift;
        if (!(b & 0x80)) {
            if (b == 0 && shift > 0) break;     // not the shortest form
            return v;
        }
    }
    in->failed = true;
    return 0;
}

static uint64_t get_le(reader_t *in, int bytes)
{
    uint64_t v = 0;
    for (int i = 0; i < bytes; i++) v |= (uint64_t)get_byte(in) << (8 * i);
    return v;
}

// a section of the given type: its contents become a reader of their own
static reader_t get_section(reader_t *in, uint8_t type)
{
    reader_t section = { 0 };
    if (get_byte(in) != type) in->failed = true;
    uint64_t len = get_varint(in);
    if (in->failed || len > in->len - in->at) {
        in->failed = true;
        return section;
    }
    section = (reader_t){ .bytes = in->bytes + in->at, .len = (size_t)len };
    in->at += (size_t)len;
    return section;
}


/*
    The proof section: the start (pointed to, in the file's bytes) and the log, which must hold
    only purchases of upgrades that exist. Returns why it is refused, or nullptr.
*/
static const char *get_proof(reader_t proof, step_log_t *log, const uint8_t **start, size_t *start_len)
{
    uint64_t len = get_varint(&proof);
    if (proof.failed || len > proof.len - proof.at) return "damaged";
    *start = proof.bytes + proof.at;
    *start_len = (size_t)len;
    proof.at += (size_t)len;
    uint64_t count = get_varint(&proof);
    if (proof.failed || count > proof.len - proof.at) return "damaged";     // a token takes a byte at least
    uint64_t *tokens = malloc(((size_t)count + 1) * sizeof *tokens);
    if (tokens == nullptr) return "memory";
    bool purchases_ok = true;           // only upgrades that exist are bought
    for (uint64_t i = 0; i < count; i++) {
        tokens[i] = get_varint(&proof);
        purchases_ok = purchases_ok && (tokens[i] < LOG_PURCHASE + UPGRADE_COUNT || tokens[i] >= LOG_RUN);
    }
    bool ok = !proof.failed && proof.at == proof.len && purchases_ok && log_from_tokens(log, tokens, (size_t)count);
    free(tokens);
    return ok ? nullptr : "damaged";
}


/*
    A message about versions that do not match, with the numbers in it (each written as v3, as
    everywhere the player sees one). It lives in a static buffer, valid until the next such
    message.
*/
static const char *mismatch(const char *format, ...)
{
    static char message[160];
    va_list args;
    va_start(args, format);
    vsnprintf(message, sizeof message, format, args);
    va_end(args);
    return message;
}


// the frame: the magic, the version and the checksum; the sections are left in the reader
static const char *get_frame(reader_t *file, const uint8_t *in, size_t len, const char magic[8], uint32_t version, const char *what)
{
    static char error[100];
    if (len < 8 + 4 + 8 || memcmp(in, magic, 8) != 0) {
        snprintf(error, sizeof error, "not an ESK %s file", what);
        return error;
    }
    *file = (reader_t){ .bytes = in, .len = len - 8, .at = 8 };
    uint64_t file_version = get_le(file, 4);
    if (file_version != version) {
        return mismatch("the %s file has an unsupported version (v%llu, expected v%u)", what,
                        (unsigned long long)file_version, version);
    }
    reader_t sum = { .bytes = in + len - 8, .len = 8 };
    if (get_le(&sum, 8) != checksum(in, len - 8)) {
        snprintf(error, sizeof error, "the %s file is invalid (checksum mismatch)", what);
        return error;
    }
    return nullptr;
}


/*
    Everything is checked before anything is kept: the frame (magic, version, checksum, the
    sections in order, nothing after them), the rules, the header's values, both snapshots and
    the log. Only then is the game filled.
*/
const char *game_from_bytes(game_t *game, const uint8_t *in, size_t len)
{
    *game = (game_t){ 0 };
    reader_t file;
    const char *bad_frame = get_frame(&file, in, len, MAGIC, SAVE_VERSION, "world");
    if (bad_frame != nullptr) return bad_frame;

    reader_t header = get_section(&file, SECTION_HEADER);
    reader_t world = get_section(&file, SECTION_WORLD);
    reader_t proof = get_section(&file, SECTION_PROOF);
    if (get_byte(&file) != SECTION_END || file.at != file.len) file.failed = true;
    if (file.failed) return "the world file is damaged";

    uint64_t game_rules = get_varint(&header), automata_rules = get_varint(&header);
    play_state_t state = { .score = get_varint(&header) };
    bool levels_ok = true;
    for (size_t i = 0; i < UPGRADE_COUNT; i++) {
        uint64_t level = get_varint(&header);
        levels_ok = levels_ok && level <= UINT32_MAX;
        state.levels[i] = (uint32_t)level;
    }
    uint64_t ticks = get_varint(&header), actions = get_varint(&header), purchases = get_varint(&header);
    uint64_t played_ms = get_varint(&header);
    uint8_t mode = get_byte(&header), speed = get_byte(&header), won = get_byte(&header);
    if (header.failed || header.at != header.len || !levels_ok || mode >= MODE_COUNT || speed >= SPEED_COUNT || won > 1) {
        return "the world file is damaged";
    }
    state.won = won;
    if (game_rules != GAME_RULES || automata_rules != AUTOMATA_RULES) {
        return mismatch("a world with unsupported rules (game v%llu and automata v%llu, expected v%u and v%u)",
                        (unsigned long long)game_rules, (unsigned long long)automata_rules, GAME_RULES, AUTOMATA_RULES);
    }

    const uint8_t *start;
    size_t start_len;
    const char *bad_proof = get_proof(proof, &game->log, &start, &start_len);
    if (bad_proof != nullptr) return strcmp(bad_proof, "memory") == 0 ? "not enough memory to load the world" : "the world file is damaged";
    if (game->log.ticks != ticks || game->log.actions != actions || game->log.purchases != purchases) {
        game_free(game);
        return "the world file is damaged";
    }

    // both snapshots must decode; the start is kept as bytes, the world as an automata
    automata_t *check = automata_decode(start, (size_t)start_len, CACHE_OFF);
    game->automata = check != nullptr ? automata_decode(world.bytes, world.len, GAME_CACHE) : nullptr;
    automata_free(check);
    game->start = malloc((size_t)start_len + 1);
    game->checkpoint = malloc(world.len + 1);
    if (check == nullptr || game->automata == nullptr || game->start == nullptr || game->checkpoint == nullptr) {
        bool refused = check == nullptr || game->automata == nullptr;
        bool older = start_len > 0 && start[0] != AUTOMATA_SNAPSHOT_VERSION;     // a snapshot's first byte is its version
        unsigned found = start_len > 0 ? start[0] : 0;
        game_free(game);
        if (older) {
            return mismatch("a world file with an unsupported version (snapshot v%u, expected v%u)", found,
                            (unsigned)AUTOMATA_SNAPSHOT_VERSION);
        }
        return refused ? "the world file is damaged" : "not enough memory to load the world";
    }
    memcpy(game->start, start, (size_t)start_len);
    game->start_len = (size_t)start_len;
    memcpy(game->checkpoint, world.bytes, world.len);
    game->checkpoint_len = world.len;
    game->checkpoint_steps = ticks + actions + purchases;
    game->checkpoint_state = state;
    game->mode = mode;
    game->speed = speed;
    game->state = state;
    game->played_ms = played_ms;
    return nullptr;
}


bool file_read(const char *path, uint8_t **out, size_t *len)
{
    FILE *f = fopen(path, "rb");
    if (f == nullptr) return false;
    uint8_t *bytes = nullptr;
    size_t got_all = 0, cap = 0;
    bool ok = true;
    while (ok) {
        if (got_all == cap) {
            cap = cap ? 2 * cap : 65536;
            uint8_t *grown = realloc(bytes, cap + 1);
            if (grown == nullptr) {
                ok = false;
                break;
            }
            bytes = grown;
        }
        size_t got = fread(bytes + got_all, 1, cap - got_all, f);
        got_all += got;
        if (got == 0) break;
    }
    if (ferror(f)) ok = false;
    fclose(f);
    if (!ok) {
        free(bytes);
        return false;
    }
    bytes[got_all] = 0;         // there is always room for it: text can be read as a string
    *out = bytes;
    *len = got_all;
    return true;
}


const char *game_load(game_t *game, const char *path)
{
    *game = (game_t){ 0 };
    uint8_t *bytes;
    size_t len;
    if (!file_read(path, &bytes, &len)) return "failed to read world file";
    const char *error = game_from_bytes(game, bytes, len);
    free(bytes);
    return error;
}


/*
    The frame and the header are checked first, then the proof replayed: a proof that does not
    replay to the end is refused.
*/
const char *game_from_proof_bytes(game_t *game, const uint8_t *in, size_t len)
{
    *game = (game_t){ 0 };
    reader_t file;
    const char *bad_frame = get_frame(&file, in, len, PROOF_MAGIC, PROOF_VERSION, "proof");
    if (bad_frame != nullptr) return bad_frame;
    reader_t header = get_section(&file, SECTION_HEADER);
    reader_t proof = get_section(&file, SECTION_PROOF);
    if (get_byte(&file) != SECTION_END || file.at != file.len) file.failed = true;
    uint64_t game_rules = get_varint(&header), automata_rules = get_varint(&header);
    uint8_t mode = get_byte(&header);
    if (file.failed || header.failed || header.at != header.len || mode >= MODE_COUNT) return "the proof file is damaged";
    if (game_rules != GAME_RULES) {
        return mismatch("this proof version is not supported (game rules v%llu, expected v%u)",
                        (unsigned long long)game_rules, GAME_RULES);
    }
    if (automata_rules != AUTOMATA_RULES) {
        return mismatch("this proof version is not supported (automata rules v%llu, expected v%u)",
                        (unsigned long long)automata_rules, AUTOMATA_RULES);
    }

    step_log_t log = { 0 };
    const uint8_t *start;
    size_t start_len;
    const char *bad_proof = get_proof(proof, &log, &start, &start_len);
    if (bad_proof != nullptr) return strcmp(bad_proof, "memory") == 0 ? "not enough memory to load the proof" : "the proof file is damaged";
    if (!game_from_proof(game, start, start_len, mode, &log)) return "failed to replay the proof (an invalid start or step, or out of memory)";
    return nullptr;
}


const char *game_load_proof(game_t *game, const char *path)
{
    *game = (game_t){ 0 };
    uint8_t *bytes;
    size_t len;
    if (!file_read(path, &bytes, &len)) return "the proof file could not be read";
    const char *error = game_from_proof_bytes(game, bytes, len);
    free(bytes);
    return error;
}
