const fromInstant = Temporal.Instant.from;
console.log(fromInstant("1970-01-01T00:00:00.123456789Z").epochMilliseconds);
