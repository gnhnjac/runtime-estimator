#include <stdio.h>
#include <stdlib.h>
#include "../src/RuntimeTracker.h"

int main(int argc, char* argv[]) {
    
	int x = 0;
	
	for (int i = 0; i < 10000000; i++) {
		
		x++;
		
	}
	
    return 0;
}
