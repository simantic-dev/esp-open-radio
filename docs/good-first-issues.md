# Good first issues

Each item is small and checkable. Put results in an issue using the measurement template.

1. **Run the host tests on your machine** (`tests/host/run.sh`) and report the OS and compiler if anything fails.
2. **Reproduce E144 on your board** for one cell (30 ms, encryption on): flash `examples/nimble-peripheral` and `tools/bench-central`, run 10 times, report failed/total and your silicon revision. A second board is the most useful data this project can get.
3. **Run `tools/spec_check.py`** on a capture of your own (`tools/sniff_follow.py`) and say whether R1-R4 agree with the numbers in E144.
4. **Phone test**: connect nRF Connect on a phone to `examples/nimble-peripheral`, read the characteristic, and report phone model, OS and interval. The steps are in [`test-matrix.md`](test-matrix.md).
5. **Make `tools/trace/*.py` portable**: they were written on one machine; remove the remaining assumptions (serial port names, `esptool` module path).
6. **Add a test** to `tests/host/` for an LL control procedure that `test_conn.c` does not cover yet.
7. **Document one register field**: pick an unexplained value (for example CS1 `+0x1a`, E105) in `docs/measured-behaviour.md` and design a black-box experiment that would decide its meaning. Do not read vendor code to answer it.
