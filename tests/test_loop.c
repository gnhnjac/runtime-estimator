#include <stdio.h>
#include <windows.h>
#include <stdlib.h>
#include <time.h>

int main(int argc, char** argv) {
    srand((unsigned int)time(NULL));
    
    printf("[Main] Starting infinite loop visualization test...\n");
    printf("[Main] Open http://localhost:8080/src/telemetry_viewer.html to watch the CFG updates.\n");
    
    int cycle = 0;
    while (1) {
        printf("\n--- Start of Cycle %d ---\n", cycle++);
        
        // 1. Inner loop running a fixed number of iterations
        printf("[Main] Entering Loop 1 (Fixed iterations)\n");
        for (int i = 0; i < 4; i++) {
            printf("  Loop 1 Iteration %d\n", i);
            Sleep(150);
        }
        
        // 2. Inner loop with conditional branching
        printf("[Main] Entering Loop 2 (Random branch choices)\n");
        for (int j = 0; j < 3; j++) {
            if (rand() % 2 == 0) {
                printf("  Loop 2: Branch Alpha selected (longer delay)\n");
                Sleep(350);
            } else {
                printf("  Loop 2: Branch Beta selected (shorter delay)\n");
                Sleep(100);
            }
        }
        
        printf("[Main] End of cycle. Waiting 1 second...\n");
        Sleep(1000);
    }
    
    return 0;
}
