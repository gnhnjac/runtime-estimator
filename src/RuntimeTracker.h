#ifndef RUNTIME_TRACKER_H
#define RUNTIME_TRACKER_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Registers the main source file path being profiled.
 * Called at startup by constructor functions injected by the LLVM pass.
 */
void register_source_file(const char* filepath);

/**
 * Registers a basic block in the program's CFG.
 * Called at startup by constructor functions injected by the LLVM pass.
 */
void register_block(uint32_t block_id, const char* name, int is_exit, int is_loop_header, uint32_t static_trip_count);

/**
 * Registers a directed edge between two basic blocks in the CFG.
 * Called at startup to build the graph representation.
 */
void register_cfg_edge(uint32_t from_block, uint32_t to_block);

/**
 * Marks a registered edge as a loop back-edge.
 * Called at startup to identify loops.
 */
void mark_edge_as_backedge(uint32_t from_block, uint32_t to_block);



/**
 * Telemetry callback called when entering a basic block.
 * Computes moving averages of execution times, updates transition frequencies,
 * and calculates the remaining ETA to exit using the most probable path.
 */
void update_runtime_eta(uint32_t block_id);

/**
 * Query the latest calculated remaining execution time in CPU cycles.
 * Returns the estimated cycles remaining until program exit.
 */
uint64_t get_remaining_eta(void);

/**
 * Prints a summary of the CFG blocks, their measured weights, 
 * transition counts, and exit statistics. Called automatically at exit.
 */
void print_runtime_summary(void);

#ifdef __cplusplus
}
#endif

#endif // RUNTIME_TRACKER_H
