// RUN: %tsllvm build %e2e/date/date_host_zone.js --emit llvm-ir -O0 -o - | FileCheck %s

// CHECK: @{{.*}}system_zone_loaded{{.*}} = internal thread_local
// CHECK: call {{.*}}@getenv(
// CHECK: call {{.*}}@tzset(
// CHECK: call {{.*}}@localtime_r(
