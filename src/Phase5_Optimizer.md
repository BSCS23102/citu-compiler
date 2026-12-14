# Phase 5: Intermediate Code Optimizers

## Pipeline

The compiler validates the source AST, lowers it to typed three-address code
(TAC), runs Optimizer 1 followed by Optimizer 2, lowers the optimized TAC back
to the existing AST backend, and emits 8086 MASM/TASM assembly:

```text
Citu source -> lexer/parser -> semantic analyzer -> TAC generator
            -> Optimizer 1 -> Optimizer 2 -> AST adapter -> assembly
```

The existing target backend remains AST-based. The AST adapter preserves the
optimized TAC semantics while allowing the earlier code generator to remain
usable for Phase 4 tests.

## TAC data structures

`citu::ir::Program` contains:

- A deterministic symbol table mapping generated identifiers to source names,
  types, and temporary status.
- An ordered instruction vector.
- Typed operands representing variables, integer literals, or character
  literals.

The supported instructions are copy, add, subtract, multiply, divide, label,
unconditional jump, and jump-if-zero. Variable identifiers are generated as
`v0`, `v1`, etc.; temporaries as `t0`, `t1`, etc.; labels as `L0`, `L1`, etc.
Unique identifiers preserve lexical shadowing after source scopes are lowered.

Optimizer 1 uses a variable-to-constant/copy table within each basic block.
Optimizer 2 builds basic blocks and a control-flow graph, uses available
expressions for common-subexpression elimination, and uses live-in/live-out
sets for dead-code elimination.

## Text file format

The compiler can write three inspection files with `--dump-ir <prefix>`:

- `<prefix>.unoptimized.tac`: TAC emitted from the semantically valid AST.
- `<prefix>.optimized1.tac`: output after local optimization.
- `<prefix>.optimized2.tac`: output after global optimization.

Example:

```text
# Citu TAC v1
var v0 : int32 # seed
var t0 : int32
t0 = 5 + 3
v0 = t0
L0:
ifz v0 goto L1
goto L0
L1:
```

Each TAC file starts with `# Citu TAC v1`, followed by zero or more `var`
declarations and then instructions, one per line. Arithmetic uses `+`, `-`,
`*`, and `/`; labels end with `:`; jumps use `goto label` and `ifz value goto
label`. The compiler pipeline passes typed `Program` objects between stages;
the text files are deterministic stage dumps for inspection and submission,
not separate optimizer command-line inputs.

The current Citu language has no `print` statement, so optimizer examples use
TAC dumps and loop conditions rather than printed values. Unreachable-code
elimination is tested with a direct TAC control-flow test because the current
source grammar does not express arbitrary jumps.

## Implemented pass scope

Optimizer 1 implements:

- Integer constant folding, including signed division with truncation toward
  zero; division by zero remains a runtime operation.
- Local constant and copy propagation.
- Algebraic identities for addition/subtraction by zero, multiplication by
  zero or one, and division by one.
- Strength reduction of multiplication by two to addition.

Optimizer 2 implements:

- Common-subexpression elimination using control-flow availability.
- Dead-code elimination using liveness analysis; division instructions are
  retained because they can terminate with a divide-by-zero error.
- Unreachable basic-block removal.

Loop-invariant code motion and redundant-jump elimination are not implemented
in this scope.
