#include <stdio.h>
#include <stdlib.h>
#include "../src/RuntimeTracker.h"

// Volatile delays to prevent compiler optimizing out the loops
void delay(int count) {
    volatile int x = 0;
    for (int i = 0; i < count; i++) {
        x += i;
    }
}

int main(int argc, char* argv[]) {
    int branch_choice = 0;
    if (argc > 1) {
        branch_choice = atoi(argv[1]);
    }
    
    printf("[Main] Starting simple test application with choice: %d\n", branch_choice);
    
    printf("[Main] Entering Phase 1 (Initial delay)...\n");
    delay(15000000); // Baseline execution
    
    // Query and display remaining execution time from the C API
    printf("[Main] Querying ETA via API: %llu cycles remaining\n", get_remaining_eta());
    
    printf("[Main] Entering Phase 2 (Branching decision)...\n");
    if (branch_choice == 1) {
        printf("[Main]   Taking Heavy Path...\n");
        delay(40000000); // 4x weight
    } else {
        printf("[Main]   Taking Light Path...\n");
        delay(10000000); // 1x weight
    }
    
    // Query again
    printf("[Main] Querying ETA via API: %llu cycles remaining\n", get_remaining_eta());
    
    printf("[Main] Entering Phase 3 (Final delay)...\n");
    delay(25000000); // Baseline execution
    
    printf("[Main] Querying ETA via API: %llu cycles remaining\n", get_remaining_eta());
    
    printf("[Main] Finished simple test application.\n");
    return 0;
}
