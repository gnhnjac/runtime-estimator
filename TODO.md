# TODO

* Update `avg_iters` before loop if possible. If the current block is already detected as a block, we can pass the known number of iterations if possible, which are usually saved in the IR to the runtime tracker in addition to the thing we already did that passes the number of iterations compile time if the block is a predetermined loop.
