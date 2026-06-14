#include "RuntimeTracker.h"
#include <stdio.h>
#include <stdlib.h>

#ifdef _WIN32
#include <intrin.h>
#include <windows.h>
#else
#include <pthread.h>
#include <unistd.h>
#include <time.h>
#if defined(__x86_64__) || defined(__i386__)
#include <x86intrin.h>
#endif
#endif

#define MAX_BLOCKS 8192
#define MAX_EDGES 16384
#define MAX_SUCCESSORS 16

typedef struct {
    uint32_t id;
    const char* name;
    int is_exit;
    int is_loop_header;
    uint64_t last_entry_time;
    double moving_avg_weight; // in CPU cycles
    uint32_t visit_count;
    uint32_t successors[MAX_SUCCESSORS];
    uint32_t successor_edges[MAX_SUCCESSORS];
    uint32_t successor_count;
    
    // Loop tracking fields
    uint64_t loop_start_timestamp;
    uint32_t current_loop_iterations;
    double avg_loop_duration;     // rolling average of total cycles spent in loop
    double avg_loop_iterations;   // rolling average of iterations per run
    uint32_t loop_run_count;      // number of times loop was run
} Block;

typedef struct {
    uint32_t from_block;
    uint32_t to_block;
    uint32_t transition_count;
    double probability;
    int is_backedge;
} Edge;

static Block blocks[MAX_BLOCKS];
static uint32_t num_blocks = 0;

static Edge edges[MAX_EDGES];
static uint32_t num_edges = 0;

static uint32_t active_loops[MAX_BLOCKS];
static uint32_t num_active_loops = 0;

static char source_file_path[512] = "";

static uint32_t current_block_id = 0xFFFFFFFF;
static uint64_t last_print_ms = 0;
static double latest_eta_cycles = 0.0;
static double last_printed_eta = -1.0;

// Portable timing, locks and threads abstraction
#ifdef _WIN32
static CRITICAL_SECTION telemetry_lock;
static HANDLE telemetry_thread_handle = NULL;
#define LOCK_INIT()   InitializeCriticalSection(&telemetry_lock)
#define LOCK_ENTER()  EnterCriticalSection(&telemetry_lock)
#define LOCK_LEAVE()  LeaveCriticalSection(&telemetry_lock)
#define LOCK_DELETE() DeleteCriticalSection(&telemetry_lock)
#else
static pthread_mutex_t telemetry_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_t telemetry_thread_handle;
#define LOCK_INIT()   /* Static initializer used */
#define LOCK_ENTER()  pthread_mutex_lock(&telemetry_lock)
#define LOCK_LEAVE()  pthread_mutex_unlock(&telemetry_lock)
#define LOCK_DELETE() pthread_mutex_destroy(&telemetry_lock)

static inline uint64_t __rdtsc(void) {
#if defined(__x86_64__) || defined(__i386__)
    unsigned int lo, hi;
    __asm__ __volatile__ ("rdtsc" : "=a" (lo), "=d" (hi));
    return ((uint64_t)hi << 32) | lo;
#elif defined(__aarch64__)
    uint64_t val;
    __asm__ __volatile__("mrs %0, cntvct_el0" : "=r" (val));
    return val;
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ULL + ts.tv_nsec;
#endif
}
#endif

static int program_exited = 0;

static uint64_t get_milliseconds(void) {
#ifdef _WIN32
    return GetTickCount64();
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)ts.tv_nsec / 1000000ULL;
#endif
}

void write_telemetry_json(void) {
    LOCK_ENTER();
    
    FILE* f = fopen("telemetry.json.tmp", "w");
    if (!f) {
        LOCK_LEAVE();
        return;
    }
    
    fprintf(f, "{\n");
    fprintf(f, "  \"source_filepath\": \"%s\",\n", source_file_path);
    fprintf(f, "  \"active_block\": %u,\n", current_block_id);
    fprintf(f, "  \"current_eta\": %.1f,\n", latest_eta_cycles);
    fprintf(f, "  \"program_exited\": %s,\n", program_exited ? "true" : "false");
    
    // Write blocks
    fprintf(f, "  \"blocks\": [\n");
    for (uint32_t i = 0; i < num_blocks; i++) {
        Block* b = &blocks[i];
        int is_loop_active = 0;
        for (uint32_t k = 0; k < num_active_loops; k++) {
            if (active_loops[k] == b->id) {
                is_loop_active = 1;
                break;
            }
        }
        fprintf(f, "    {\"id\": %u, \"name\": \"%s\", \"visits\": %u, \"weight\": %.1f, \"is_exit\": %d, \"is_loop_header\": %d, \"avg_loop_iterations\": %.2f, \"loop_run_count\": %u, \"current_loop_iterations\": %u, \"is_loop_active\": %d}%s\n",
                b->id, b->name ? b->name : "unnamed", b->visit_count, b->moving_avg_weight, b->is_exit, b->is_loop_header,
                b->avg_loop_iterations, b->loop_run_count, b->current_loop_iterations, is_loop_active,
                (i == num_blocks - 1) ? "" : ",");
    }
    fprintf(f, "  ],\n");
    
    // Write edges
    fprintf(f, "  \"edges\": [\n");
    if (num_edges == 0) {
        // No edges registered yet
    } else {
        for (uint32_t i = 0; i < num_edges; i++) {
            Edge* e = &edges[i];
            fprintf(f, "    {\"from\": %u, \"to\": %u, \"count\": %u, \"prob\": %.4f, \"is_backedge\": %d}%s\n",
                    e->from_block, e->to_block, e->transition_count, e->probability, e->is_backedge,
                    (i == num_edges - 1) ? "" : ",");
        }
    }
    fprintf(f, "  ]\n");
    fprintf(f, "}\n");
    
    fclose(f);
    
    // Atomically replace telemetry.json
#ifdef _WIN32
    MoveFileExA("telemetry.json.tmp", "telemetry.json", MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
#else
    rename("telemetry.json.tmp", "telemetry.json");
#endif
    
    LOCK_LEAVE();
}

#ifdef _WIN32
DWORD WINAPI telemetry_thread_func(LPVOID lpParam) {
    while (!program_exited) {
        Sleep(100); // Write updates every 100ms
        write_telemetry_json();
    }
    return 0;
}
#else
void* telemetry_thread_func(void* arg) {
    while (!program_exited) {
        usleep(100000); // Write updates every 100ms
        write_telemetry_json();
    }
    return NULL;
}
#endif

static int tracker_initialized = 0;

static void ensure_initialized(void) {
    if (!tracker_initialized) {
        LOCK_INIT();
        atexit(print_runtime_summary);
        
        // Launch background logger thread
#ifdef _WIN32
        telemetry_thread_handle = CreateThread(NULL, 0, telemetry_thread_func, NULL, 0, NULL);
#else
        pthread_create(&telemetry_thread_handle, NULL, telemetry_thread_func, NULL);
#endif
        tracker_initialized = 1;
    }
}

void register_source_file(const char* filepath) {
    ensure_initialized();
    LOCK_ENTER();
    if (filepath) {
        size_t len = 0;
        while (filepath[len] && len < sizeof(source_file_path) - 1) {
            char c = filepath[len];
            if (c == '\\') {
                source_file_path[len] = '/';
            } else {
                source_file_path[len] = c;
            }
            len++;
        }
        source_file_path[len] = '\0';
    }
    LOCK_LEAVE();
}

void register_block(uint32_t block_id, const char* name, int is_exit, int is_loop_header, uint32_t static_trip_count) {
    ensure_initialized();

    if (block_id >= MAX_BLOCKS) return;
    
    LOCK_ENTER();
    
    blocks[block_id].id = block_id;
    blocks[block_id].name = name;
    blocks[block_id].is_exit = is_exit;
    blocks[block_id].is_loop_header = is_loop_header;
    blocks[block_id].last_entry_time = 0;
    blocks[block_id].moving_avg_weight = 0.0;
    blocks[block_id].visit_count = 0;
    blocks[block_id].successor_count = 0;
    
    // Initialize loop tracking fields
    blocks[block_id].loop_start_timestamp = 0;
    blocks[block_id].current_loop_iterations = 0;
    blocks[block_id].avg_loop_duration = 0.0;
    blocks[block_id].avg_loop_iterations = (double)static_trip_count;
    blocks[block_id].loop_run_count = 0;
    
    if (block_id >= num_blocks) {
        num_blocks = block_id + 1;
    }
    
    LOCK_LEAVE();
}

static void register_cfg_edge_internal(uint32_t from_block, uint32_t to_block) {
    if (from_block >= MAX_BLOCKS || to_block >= MAX_BLOCKS) return;
    if (num_edges >= MAX_EDGES) return;
    
    // Check if edge already exists
    Block* from = &blocks[from_block];
    for (uint32_t i = 0; i < from->successor_count; i++) {
        if (from->successors[i] == to_block) {
            return;
        }
    }
    
    uint32_t edge_idx = num_edges++;
    edges[edge_idx].from_block = from_block;
    edges[edge_idx].to_block = to_block;
    edges[edge_idx].transition_count = 0;
    edges[edge_idx].probability = 0.0;
    edges[edge_idx].is_backedge = 0;
    
    if (from->successor_count < MAX_SUCCESSORS) {
        from->successors[from->successor_count] = to_block;
        from->successor_edges[from->successor_count] = edge_idx;
        from->successor_count++;
    }
}

void register_cfg_edge(uint32_t from_block, uint32_t to_block) {
    LOCK_ENTER();
    register_cfg_edge_internal(from_block, to_block);
    LOCK_LEAVE();
}

void mark_edge_as_backedge(uint32_t from_block, uint32_t to_block) {
    LOCK_ENTER();
    for (uint32_t i = 0; i < num_edges; i++) {
        if (edges[i].from_block == from_block && edges[i].to_block == to_block) {
            edges[i].is_backedge = 1;
            break;
        }
    }
    LOCK_LEAVE();
}



static void initialize_probabilities(void) {
    static int initialized = 0;
    if (initialized) return;
    
    for (uint32_t i = 0; i < num_blocks; i++) {
        Block* b = &blocks[i];
        if (b->successor_count > 0) {
            double init_prob = 1.0 / b->successor_count;
            for (uint32_t j = 0; j < b->successor_count; j++) {
                edges[b->successor_edges[j]].probability = init_prob;
            }
        }
    }
    initialized = 1;
}

static int can_block_reach(uint32_t start, uint32_t target) {
    if (start == target) return 1;
    if (start >= num_blocks || target >= num_blocks) return 0;
    
    char visited[MAX_BLOCKS];
    memset(visited, 0, num_blocks);
    
    uint32_t queue[MAX_BLOCKS];
    uint32_t head = 0;
    uint32_t tail = 0;
    
    queue[tail++] = start;
    visited[start] = 1;
    
    while (head < tail) {
        uint32_t curr = queue[head++];
        if (curr == target) return 1;
        
        Block* b = &blocks[curr];
        for (uint32_t i = 0; i < b->successor_count; i++) {
            uint32_t succ = b->successors[i];
            if (succ < num_blocks && !visited[succ]) {
                visited[succ] = 1;
                queue[tail++] = succ;
            }
        }
    }
    return 0;
}

static int can_block_reach_within_loop(uint32_t start, uint32_t target) {
    if (start == target) return 1;
    if (start >= num_blocks || target >= num_blocks) return 0;
    
    char visited[MAX_BLOCKS];
    memset(visited, 0, num_blocks);
    
    uint32_t queue[MAX_BLOCKS];
    uint32_t head = 0;
    uint32_t tail = 0;
    
    queue[tail++] = start;
    visited[start] = 1;
    
    while (head < tail) {
        uint32_t curr = queue[head++];
        if (curr == target) return 1;
        
        Block* b = &blocks[curr];
        for (uint32_t i = 0; i < b->successor_count; i++) {
            uint32_t succ = b->successors[i];
            
            // If the successor is the loop header target, we only allow transitioning
            // to it if the edge is registered as a back-edge. This prevents reachability
            // via loop entry edges from outside the loop.
            if (succ == target) {
                uint32_t edge_idx = b->successor_edges[i];
                if (!edges[edge_idx].is_backedge) {
                    continue;
                }
            }
            
            if (succ < num_blocks && !visited[succ]) {
                visited[succ] = 1;
                queue[tail++] = succ;
            }
        }
    }
    return 0;
}

static double get_avg_iteration_time(uint32_t loop_header_id) {
    Block* b = &blocks[loop_header_id];
    if (b->loop_run_count > 0 && b->avg_loop_iterations > 0.0) {
        return b->avg_loop_duration / b->avg_loop_iterations;
    }
    
    // Fallback: sum of weights of blocks inside the loop body
    double body_weight = 0.0;
    for (uint32_t i = 0; i < num_blocks; i++) {
        if (can_block_reach_within_loop(i, loop_header_id) && can_block_reach(loop_header_id, i)) {
            body_weight += blocks[i].moving_avg_weight;
        }
    }
    return body_weight;
}

static double compute_expected_eta(uint32_t block_id, double path_prob, char* visited) {
    if (block_id == 0xFFFFFFFF || block_id >= num_blocks) return 0.0;
    Block* b = &blocks[block_id];
    if (b->is_exit) return b->moving_avg_weight;
    
    // High-precision loop remaining duration algorithm
    if (b->is_loop_header && b->avg_loop_iterations > 0.0) {
        double loop_time = 0.0;
        int is_currently_active = 0;
        for (uint32_t i = 0; i < num_active_loops; i++) {
            if (active_loops[i] == block_id) {
                is_currently_active = 1;
                break;
            }
        }
        
        double avg_iter_time = get_avg_iteration_time(block_id);
        
        if (is_currently_active) {
            double remaining_iters = b->avg_loop_iterations - (double)b->current_loop_iterations;
            if (remaining_iters < 0.0) remaining_iters = 0.0;
            loop_time = remaining_iters * avg_iter_time;
        } else {
            loop_time = b->avg_loop_iterations * avg_iter_time;
        }
        
        // Sum expected time from exit successors
        double exit_expected = 0.0;
        double total_exit_prob = 0.0;
        for (uint32_t j = 0; j < b->successor_count; j++) {
            uint32_t succ_id = b->successors[j];
            if (!can_block_reach_within_loop(succ_id, block_id)) {
                total_exit_prob += edges[b->successor_edges[j]].probability;
            }
        }
        
        double norm_factor = total_exit_prob > 0.0 ? 1.0 / total_exit_prob : 1.0;
        
        for (uint32_t j = 0; j < b->successor_count; j++) {
            uint32_t succ_id = b->successors[j];
            if (!can_block_reach_within_loop(succ_id, block_id)) {
                double edge_prob = edges[b->successor_edges[j]].probability * norm_factor;
                if (path_prob * edge_prob < 0.005) continue;
                
                visited[block_id] = 1;
                exit_expected += edge_prob * compute_expected_eta(succ_id, path_prob * edge_prob, visited);
                visited[block_id] = 0;
            }
        }
        
        return loop_time + exit_expected;
    }
    
    // Avoid infinite cycles in the recursion
    if (visited[block_id]) {
        return b->moving_avg_weight;
    }
    
    visited[block_id] = 1;
    
    double expected_remaining = 0.0;
    double total_active_prob = 0.0;
    
    for (uint32_t j = 0; j < b->successor_count; j++) {
        total_active_prob += edges[b->successor_edges[j]].probability;
    }
    
    double norm_factor = total_active_prob > 0.0 ? 1.0 / total_active_prob : 1.0;
    
    for (uint32_t j = 0; j < b->successor_count; j++) {
        uint32_t succ_id = b->successors[j];
        double edge_prob = edges[b->successor_edges[j]].probability * norm_factor;
        
        // Prune paths with extremely low probability to avoid deep recursion
        if (path_prob * edge_prob < 0.005) continue;
        
        expected_remaining += edge_prob * compute_expected_eta(succ_id, path_prob * edge_prob, visited);
    }
    
    visited[block_id] = 0; // Backtrack
    
    return b->moving_avg_weight + expected_remaining;
}

void update_runtime_eta(uint32_t block_id) {
    uint64_t now = __rdtsc();
    
    if (block_id >= MAX_BLOCKS) return;
    
    LOCK_ENTER();
    
    initialize_probabilities();
    
    int is_backedge_transition = 0;
    
    // 1. Update previous block's execution time and statistics
    if (current_block_id != 0xFFFFFFFF && current_block_id < num_blocks) {
        Block* prev = &blocks[current_block_id];
        if (now > prev->last_entry_time) {
            uint64_t duration = now - prev->last_entry_time;
            double measured = (double)duration;

            // Outlier clamping to prevent context switches/scheduling spikes from corrupting the moving average
            if (prev->visit_count > 50) {
                double max_allowed = prev->moving_avg_weight * 3.0;
                if (max_allowed < 200.0) max_allowed = 200.0;
                if (measured > max_allowed) {
                    measured = max_allowed;
                }
            }
            
            // Rolling average: progressive inertia for high stability
            double alpha = 0.98;
            if (prev->visit_count < 100) {
                alpha = 0.95;
            } else if (prev->visit_count >= 1000) {
                alpha = 0.999;
            }
            
            if (prev->visit_count == 0) {
                prev->moving_avg_weight = measured;
            } else {
                prev->moving_avg_weight = alpha * prev->moving_avg_weight + (1.0 - alpha) * measured;
            }
            prev->visit_count++;
            
            // Update edge transition counts
            int edge_found = 0;
            for (uint32_t j = 0; j < prev->successor_count; j++) {
                if (prev->successors[j] == block_id) {
                    uint32_t edge_idx = prev->successor_edges[j];
                    edges[edge_idx].transition_count++;
                    edge_found = 1;
                    is_backedge_transition = edges[edge_idx].is_backedge;
                    break;
                }
            }
            
            // If the edge was not statically registered (e.g. interprocedural transition)
            // dynamically register it at runtime!
            if (!edge_found) {
                register_cfg_edge_internal(current_block_id, block_id);
                // Now find the newly created edge and increment its count
                for (uint32_t j = 0; j < prev->successor_count; j++) {
                    if (prev->successors[j] == block_id) {
                        uint32_t edge_idx = prev->successor_edges[j];
                        edges[edge_idx].transition_count++;
                        edge_found = 1;
                        break;
                    }
                }
            }
            
            // Re-normalize probabilities for previous block's outgoing edges
            if (edge_found) {
                uint32_t total_transitions = 0;
                for (uint32_t j = 0; j < prev->successor_count; j++) {
                    total_transitions += edges[prev->successor_edges[j]].transition_count;
                }
                if (total_transitions > 0) {
                    for (uint32_t j = 0; j < prev->successor_count; j++) {
                        uint32_t edge_idx = prev->successor_edges[j];
                        edges[edge_idx].probability = (double)edges[edge_idx].transition_count / total_transitions;
                    }
                }
            }
        }
    }
    
    // Check if we exited any active loops
    for (int i = (int)num_active_loops - 1; i >= 0; i--) {
        uint32_t L = active_loops[i];
        if (L != block_id && !can_block_reach_within_loop(block_id, L)) {
            // Exited loop L!
            if (now > blocks[L].loop_start_timestamp) {
                uint64_t loop_duration = now - blocks[L].loop_start_timestamp;
                double loop_alpha = 0.95;
                if (blocks[L].loop_run_count == 0) {
                    blocks[L].avg_loop_duration = (double)loop_duration;
                    blocks[L].avg_loop_iterations = (double)blocks[L].current_loop_iterations;
                } else {
                    blocks[L].avg_loop_duration = loop_alpha * blocks[L].avg_loop_duration + (1.0 - loop_alpha) * (double)loop_duration;
                    blocks[L].avg_loop_iterations = loop_alpha * blocks[L].avg_loop_iterations + (1.0 - loop_alpha) * (double)blocks[L].current_loop_iterations;
                }
                blocks[L].loop_run_count++;
            }
            blocks[L].current_loop_iterations = 0; // Reset loop iteration counter on exit
            
            // Remove L from active_loops
            for (uint32_t k = (uint32_t)i; k < num_active_loops - 1; k++) {
                active_loops[k] = active_loops[k + 1];
            }
            num_active_loops--;
        }
    }
    
    // If block_id is a loop header, update its active loop state
    if (blocks[block_id].is_loop_header) {
        int active_idx = -1;
        for (uint32_t i = 0; i < num_active_loops; i++) {
            if (active_loops[i] == block_id) {
                active_idx = (int)i;
                break;
            }
        }
        
        if (active_idx == -1) {
            // Entered loop from outside!
            if (num_active_loops < MAX_BLOCKS) {
                active_loops[num_active_loops++] = block_id;
            }
            blocks[block_id].loop_start_timestamp = now;
            blocks[block_id].current_loop_iterations = 0;
        } else {
            // We were already in the loop. If the incoming transition was a back-edge, increment iterations
            if (is_backedge_transition) {
                blocks[block_id].current_loop_iterations++;
            }
        }
    }
    
    // 2. Calculate expected ETA
    static char visited_in_path[MAX_BLOCKS];
    for (uint32_t i = 0; i < num_blocks; i++) {
        visited_in_path[i] = 0;
    }
    
    double eta_cycles = compute_expected_eta(block_id, 1.0, visited_in_path);
    latest_eta_cycles = eta_cycles;
    
    LOCK_LEAVE();
    
    // 3. Rate-limited logging (outside of lock to minimize hold time)
    uint64_t now_ms = get_milliseconds();
    double diff_percent = last_printed_eta < 0.0 ? 1.0 : (double)llabs((long long)(eta_cycles - last_printed_eta)) / last_printed_eta;
    if ((diff_percent > 0.10 && now_ms - last_print_ms >= 100) || (now_ms - last_print_ms >= 1000)) {
        double us = eta_cycles / 2500.0;
        fprintf(stderr, "[ETA] Block %u (%s) -> Expected ETA: %.0f cycles (~%.2f us)\n", 
                block_id, blocks[block_id].name ? blocks[block_id].name : "unnamed", eta_cycles, us);
        last_print_ms = now_ms;
        last_printed_eta = eta_cycles;
    }
    
    // 4. Mark entry into the new block AFTER all computations and logging are finished.
    // This completely excludes telemetry/IO overhead from the next block's duration measurement.
    LOCK_ENTER();
    Block* curr = &blocks[block_id];
    curr->last_entry_time = __rdtsc();
    current_block_id = block_id;
    LOCK_LEAVE();
}

uint64_t get_remaining_eta(void) {
    uint64_t val;
    LOCK_ENTER();
    val = (uint64_t)latest_eta_cycles;
    LOCK_LEAVE();
    return val;
}

void print_runtime_summary(void) {
    uint64_t now = __rdtsc();
    LOCK_ENTER();
    
    // Finalize any loops that were still active when program terminated
    for (uint32_t i = 0; i < num_active_loops; i++) {
        uint32_t L = active_loops[i];
        if (now > blocks[L].loop_start_timestamp) {
            uint64_t loop_duration = now - blocks[L].loop_start_timestamp;
            double loop_alpha = 0.95;
            if (blocks[L].loop_run_count == 0) {
                blocks[L].avg_loop_duration = (double)loop_duration;
                blocks[L].avg_loop_iterations = (double)blocks[L].current_loop_iterations;
            } else {
                blocks[L].avg_loop_duration = loop_alpha * blocks[L].avg_loop_duration + (1.0 - loop_alpha) * (double)loop_duration;
                blocks[L].avg_loop_iterations = loop_alpha * blocks[L].avg_loop_iterations + (1.0 - loop_alpha) * (double)blocks[L].current_loop_iterations;
            }
            blocks[L].loop_run_count++;
        }
    }
    num_active_loops = 0;
    
    LOCK_LEAVE();

    // 1. Terminate logging thread
    program_exited = 1;
#ifdef _WIN32
    if (telemetry_thread_handle) {
        WaitForSingleObject(telemetry_thread_handle, INFINITE);
        CloseHandle(telemetry_thread_handle);
        telemetry_thread_handle = NULL;
    }
#else
    pthread_join(telemetry_thread_handle, NULL);
#endif
    
    // 2. Write final telemetry snapshot
    write_telemetry_json();
    
    // 3. Print final report
    fprintf(stderr, "\n=== Runtime Tracer Profiling Summary ===\n");
    fprintf(stderr, "%-8s %-25s %-12s %-18s\n", "BlockID", "Name", "Visits", "Avg Weight (cycles)");
    fprintf(stderr, "------------------------------------------------------------\n");
    for (uint32_t i = 0; i < num_blocks; i++) {
        Block* b = &blocks[i];
        if (b->visit_count > 0 || b->last_entry_time > 0) {
            fprintf(stderr, "%-8u %-25s %-12u %-18.1f\n", 
                    b->id, b->name ? b->name : "unnamed", b->visit_count, b->moving_avg_weight);
        }
    }
    
    fprintf(stderr, "\nBranch Transition Probabilities:\n");
    for (uint32_t i = 0; i < num_edges; i++) {
        Edge* e = &edges[i];
        if (e->transition_count > 0) {
            fprintf(stderr, "  Block %u (%s) -> Block %u (%s): count=%u, prob=%.2f\n",
                    e->from_block, blocks[e->from_block].name ? blocks[e->from_block].name : "",
                    e->to_block, blocks[e->to_block].name ? blocks[e->to_block].name : "",
                    e->transition_count, e->probability);
        }
    }
    fprintf(stderr, "========================================\n\n");
    
    LOCK_DELETE();
}
