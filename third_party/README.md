# Third-party runtime code

| Dependency | Pin | License used here | Build patches |
| --- | --- | --- | --- |
| [Ryu](https://github.com/ulfjack/ryu) | `4c0618b0e44f7ef027ebae05d2cc7812048f7c8f` | [Boost Software License 1.0](ryu/LICENSE-Boost) | |
| [simdutf](https://github.com/simdutf/simdutf) | `v9.3.2` (`8d82299606e675b50de8dc16fd118aae4b65bfde`) | [MIT](simdutf/LICENSE-MIT) | [Static UTF dispatch](patches/simdutf/0001-static-utf-dispatch.patch) |
| [Temporal](https://github.com/boa-dev/temporal) | `v0.2.3` (`c003cc92325e19b26f8ee2f85e4a47d98cbcc781`) | [MIT](temporal/LICENSE-MIT) or [Apache-2.0](temporal/LICENSE-Apache) | [C API Duration features](patches/temporal/0001-capi-duration-features.patch), [fixed-offset Instant formatting](patches/temporal/0002-capi-fixed-offset-instant.patch) |
| [fast_float](https://github.com/fastfloat/fast_float) | `v9.0.0` (`7b546290044a3ad1f44ca7a36f42356048cc4f57`) | [MIT](fast_float/LICENSE-MIT) | |
