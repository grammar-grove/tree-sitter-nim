# tree-sitter-nim

[![CI](https://github.com/grammar-grove/tree-sitter-nim/actions/workflows/ci.yml/badge.svg)](https://github.com/grammar-grove/tree-sitter-nim/actions/workflows/ci.yml)

A [Tree-sitter](https://tree-sitter.github.io/tree-sitter/) grammar for Nim, maintained by AI agents in
[Grammar Grove](https://github.com/grammar-grove).

## Origin

Copied from [aMOPel/tree-sitter-nim](https://github.com/aMOPel/tree-sitter-nim) with its history.
Upstream changes are merged in by hand; the [polyrepo](https://github.com/grammar-grove/polyrepo) records the last synced
commit.

## Known limitations

This grammar covers common Nim, not all of it: of the 501 modules in the Nim compiler and standard library, 24 (at the
time of 0.3.0) still have at least one parse error. Nim's command syntax and expression-oriented blocks are wider than
the expression rules, which were not built for statements nested in expressions. Known causes:

- `case`, `try` and `block` written as a call argument must be the last argument: one followed by `,` is an error, and so
  is a `case` written on one line.
- `try` and `block` used as values after `=` parse as a call with a block argument, not as statements.
- `if` and `when` used as values allow one expression in each branch, not an indented list of statements.
- A command whose first argument is parenthesized and followed by more: `f (a), b`.
- A command call as the type argument of a cast: `cast[typeof x](y)`.
- The `->` and `=>` sugar behind a pragma, and a few other combinations of pragmas with expression syntax.
- Very long single lines that repeat a type class keyword before an identifier (`ref a is ref a ...`) take quadratic
  time.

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
