#include <cstdio>

#include "xdk/dsound_stream_diag.h"

namespace {

int g_fails = 0;

void Expect(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL %s\n", what);
        g_fails++;
    } else {
        std::printf("PASS %s\n", what);
    }
}

}  // namespace

int main() {
    int left = 2;
    Expect(dsound_stream_diag::Take(left), "first log slot is taken");
    Expect(dsound_stream_diag::Take(left), "second log slot is taken");
    Expect(!dsound_stream_diag::Take(left), "a spent log budget stays quiet");
    Expect(left == 0, "a spent log budget stays at zero");
    Expect(dsound_stream_diag::LogEvent(true, left), "audio diag logs a stream event after the budget is spent");
    Expect(!dsound_stream_diag::LogEvent(false, left), "without audio diag a spent budget stays quiet");
    int fresh = 1;
    Expect(dsound_stream_diag::LogEvent(false, fresh), "without audio diag the first stream event is logged");

    Expect(dsound_stream_diag::Starved(true, false, true), "an active stream with no packets is starved");
    Expect(!dsound_stream_diag::Starved(false, false, true), "a quiet stream is not starved");
    Expect(!dsound_stream_diag::Starved(true, true, true), "a stream that is ending is not starved");
    Expect(!dsound_stream_diag::Starved(true, false, false), "a stream with packets is not starved");

    Expect(dsound_stream_diag::LogUnderrun(1), "the first underrun is logged");
    Expect(dsound_stream_diag::LogUnderrun(8), "the eighth underrun is logged");
    Expect(!dsound_stream_diag::LogUnderrun(9), "later underruns wait for the sample interval");
    Expect(dsound_stream_diag::LogUnderrun(256), "every 256th underrun is logged");
    return g_fails ? 1 : 0;
}
