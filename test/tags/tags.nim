const PiApprox = 3.14
#     ^ definition.constant

type
  Shape = ref object of RootObj
# ^ definition.class
    name: string
  Color = enum
# ^ definition.enum
    red, green
  Meters* = float
# ^ definition.type

var created = 0
#   ^ definition.variable

proc square(x: float): float =
#    ^ definition.function
  x * x

method area(s: Shape): float {.base.} =
#      ^ definition.method
  0.0

template twice(body: untyped) =
#        ^ definition.macro
  body

echo square(2.0)
# <- reference.call
#    ^ reference.call
