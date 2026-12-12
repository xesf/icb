# Global variables (`globals`)

A plain text file in the global cluster `g/g`, the same in both games. It
declares every global script variable with its starting value. Scripts
read and write the variables by name hash (`push_global`, `pop_global`,
`docs/formats/scripts.md`). Code: `src/script/globals.c`. List them with
`icbtool globals data/<game>/g/g`.

```
demo 0
chi_held 0
car4laser 1
test_var1
```

The reader (ICB `0x439010`, ED `0x43e9d0`) takes a name (letters, digits,
`_`), skips everything else, takes the digits that follow, and skips
everything else again, until the end of the file:

- Only digits are a value: `-3` declares 3. No file uses a sign.
- A name with no number gets 0, and the word after it is the next name
  (`test_var1` in ICB).
- The ICB file starts with a line break, which declares a variable with an
  empty name (hash 0).

ICB declares 89 variables, ED 18.

## The table at run time

Up to 256 variables, each a (hash, value) pair with a "set" flag, kept
sorted by hash and searched by halving (ICB `0x480480`, ED `0x479e40`).

- **Declare** (`InitVariable`, ICB `0x480520`) appends and marks the table
  unsorted. The next lookup sorts the table and still answers "not found",
  so declaring a name again straight after another declaration stores it
  twice.
- **Set** (`SetVariable`, ICB `0x480590`) only changes declared variables,
  and marks them set.
- **Get** (`GetVariable`, ICB `0x4805d0`) returns 0 for undeclared names.
  The script interpreter reads in "warn" mode: the first read of a
  variable no script has set yet logs "accessed before it was set".

All these messages go to empty error functions in the release builds.
