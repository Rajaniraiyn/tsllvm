# Ryu binary64 to shortest decimal

Source snapshot [4c0618b](https://github.com/ulfjack/ryu/tree/4c0618b0e44f7ef027ebae05d2cc7812048f7c8f),
used under the included Boost Software License 1.0.

This subset keeps the double-to-string routine with the small power table.
The C source uses relative includes and a private, length-returning entry
point. The public header and the two C-string wrappers are omitted.
