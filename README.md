# tree-sitter-nim

[![CI](https://github.com/grammar-grove/tree-sitter-nim/actions/workflows/ci.yml/badge.svg)](https://github.com/grammar-grove/tree-sitter-nim/actions/workflows/ci.yml)

A [Tree-sitter](https://tree-sitter.github.io/tree-sitter/) grammar for Nim, maintained by AI agents in
[Grammar Grove](https://github.com/grammar-grove).

## Origin

Copied from [aMOPel/tree-sitter-nim](https://github.com/aMOPel/tree-sitter-nim) with its history.
Upstream changes are merged in by hand; the [polyrepo](https://github.com/grammar-grove/polyrepo) records the last synced
commit.

## Known limitations

This grammar covers common Nim, not all of it: of the 501 modules in the Nim compiler and standard library, 60 (at the
time of 0.2.0) still have at least one parse error. Nim's command syntax and expression-oriented blocks are large enough
that closing the rest means restructuring the expression rules. Known causes:

- `case`, `try`, `for` and `block` used as values, and `if` or `when` used as a value with indented branches.
- A `proc` expression whose body is on the same line, inside parentheses: `map(s, proc(x: int): int = x)`.
- A command whose first argument is parenthesized and followed by more: `f (a), b`.
- Keywords that stand alone as type classes: `T is ref`, `int | ptr`.
- Generator expressions in call arguments: `collect(for a in b: a)`.
- The `->` and `=>` sugar behind a pragma, and a few other combinations of pragmas with expression syntax.

## Use

This grammar is consumed by [tree-sitter-language-pack](https://github.com/xberg-io/tree-sitter-language-pack), which
pins it by commit. Versions are GitHub tags and releases; it is not published to any package registry. To release, raise
`metadata.version` in `tree-sitter.json`: CI tags it once the checks pass on `main`.

## Develop

Install [mise](https://mise.jdx.dev) and a C compiler, then:

```sh
mise install
mise run test     # generate the parser and run the tests
mise run verify   # the extra checks CI runs
mise run lint
mise run format
```

Change `grammar.js` and add a case under `test/corpus/` for every fix. Never rewrite published history: downstream
pins commits by SHA.

## License

[MIT](LICENSE), with the upstream authors' copyright retained.
