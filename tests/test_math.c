#include <stdio.h>
#include <stdlib.h>

int main(int argc, char* argv[]) {
    int iterations = 5000000;
    if (argc > 1) {
        iterations = atoi(argv[1]);
    }
    
    printf("[Main] Starting tight loop math test with %d iterations...\n", iterations);
    
    double sum = 0.0;
    // This is a tightly bound mathematical loop
    for (int i = 1; i <= iterations; i++) {
        // Heavy floating point arithmetic (fmul, fadd, fdiv, fsub)
        double term = (double)i * 1.0001;
        double factor = term / 3.14159265;
        sum += factor * factor - term;
    }
    
    printf("[Main] Math computation completed. Sum: %.4f\n", sum);
    return 0;
}
