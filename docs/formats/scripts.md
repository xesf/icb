# Scripts

Each session has a `scripts` linked data file (`docs/formats/linked.md`)
with one item per compiled script, known by hash only. A script is the 4
bytes `SDS>` and bytecode that ends with a 0 token. The bytecode and the
interpreter are the same in both games; only the opcode function table
differs (419 functions in ICB, 357 in ED, with different numbering).

Code: `src/script/vm.c` (interpreter, ICB `0x480790`, ED `0x47a1a0`) and
`src/script/disasm.c`. Disassemble a session with
`icbtool script <session>.sex [hash]`. `icbtool check` decodes every script
of both games (17,133) by following the control flow: all tokens are known
and all jumps land inside their script.

## Machine

- A stack of 10 values, shared by all objects. A value is a 32-bit number
  or a pointer (to a string in the script, an object variable, or an object
  string).
- The object running the script holds its local variables. They are 32-bit
  values inside the object item, so the interpreter writes into the loaded
  `objects` file.
- Global variables are found by the hash of their name.
- A script runs until it pauses, ends, or changes script. The caller keeps
  the position where the script resumes; some tokens and function results
  move it.

The interpreter counts tokens per run and reports an error after 10,000.
Errors in the release builds are empty functions: the interpreter goes on.

## Tokens

The names are ours. Operands are little-endian and unaligned. Jump and
switch offsets are relative to the first byte of the operand.

| Token | Name | Operands | Effect |
|---:|---|---|---|
| 0 | end | | Script finished (result 1). |
| 1 | push | int32 | Push. |
| 2 | push_local_addr | int8 var | Push the address of a local variable. |
| 4 | jump_if_false | int32 off | Pop; if zero, jump. |
| 5 | jump | int32 off | Jump. |
| 6 | jump_back_if_true | int32 off | Pop; if non-zero, jump to operand − off. |
| 7 | return_value | | Pop into the caller's return value; pause without saving the position. |
| 8 | push_global | uint32 hash | Push a global variable. |
| 9 | pop_global | uint32 hash | Pop into a global variable. |
| 10 | call | int16 fn, int8 argc | Call an opcode function with the top argc values, pop them. The function's result decides what follows (below). |
| 11 | pause | | Save the position after this token; pause. |
| 12 | push_string | int8 len, len bytes | Push the address of the text (zero-terminated, len counts the 0). |
| 14 | virtual_script | int32 index, uint8 variant | Pop; if non-zero, choose script `index` of the object's script table, save the position and stop with result 2. Variant 0 chooses the logic script, variant 1 starts a player interaction (`docs/formats/objects.md`). |
| 15 | save_position | | Save the position after this token; go on. |
| 16 | push_local | int8 var | Push a local variable. |
| 17 | pop_local | int8 var | Pop into a local variable. |
| 18 | push_local_string | int8 var | Push object start + the variable's value (a string in the object). |
| 19 | skip_byte | int8 | Nothing. |
| 20 | init_error | | Reports "can't initialise". |
| 21 | switch | int32 off | Pop; look the value up in the table at off (below). |
| 22, 23 | push_0, push_1 | | Push 0 or 1. |
| 26 | push16 | int16 | Push, sign-extended. |
| 27 | push8 | int8 | Push, sign-extended. |
| 28 | push_string_at | int32 off | Push the address operand + off. |
| 30 | eq | | a == b. Binary operators pop b, then a, and push the result. Comparisons are signed. |
| 31, 32, 33, 34 | add, mul, sub, div | | 32-bit arithmetic. |
| 35, 36, 39, 41, 42 | lt, ne, gt, ge, le | | Comparisons. |
| 37, 38 | and, or | | Logical. |
| 50 | not | | top = (top == 0). |
| 51 | neg | | top = −top. |
| 52 | push_player | | Push the address of the text `player`. |
| 53 | call_value | int16 fn, int8 argc | As call, then push the function's result value; the return code is ignored. |

Switch table: a count byte n, then n − 1 cases of (int32 value, int32 off),
then the default (int32 off). Each off is relative to itself.

Return codes of an opcode function, for `call`:

| Code | Effect |
|---:|---|
| 0, 4 | Save the position after the call; pause. |
| 1 | Go on. |
| 2 | Stop with result 2; the position is not saved. |
| 3 | Pause without saving the position: the call runs again next time. |

## Script table of an object

The interpreter reads these fields of an object item (`objects` file):

| Offset | Field |
|---|---|
| 12 | Offset of the script table: 8 bytes a script, the first 4 are the script hash. |
| 16 | Offset of the local variables. |
| 20 | Offset of the object name. |
| 24 | Number of local variables. |
| 28 | Number of scripts. |
