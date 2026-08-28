---
name: writing-good-tests
description: Cargar al escribir o modificar cualquier test en test/ de ACEL_HYUN_V3, al agregar un mock a test/mock_arduino.*, o antes de cerrar una tanda de tests. Define qué hace honesto a un test Unity de este proyecto.
---

# Escribir buenos tests — ACEL_HYUN_V3 (Unity, entorno native)

Adaptado de `docs/superpowers-main/skills/test-driven-development/writing-good-tests.md`.

Un test existe para atrapar un break concreto. Dos principios gobiernan todo:

```
1. Cada test nombra el break que atrapa
2. Cada test ejercita lo real
```

## 1. Nombrá el break

Antes de escribir el cuerpo del test, respondé: **¿qué cambio en el código de
producción debería hacer fallar este test — y ese cambio es un bug o una
decisión?** Un test gana su lugar si atrapa una rama equivocada, un side effect
que falta, un argumento mal, un caso de borde, o un contrato roto.

### Valor esperado derivado a mano
Usá literales y fixtures chequeados a mano. Un esperado calculado por el código
bajo test (o sus helpers) pasa **haga lo que haga** ese código.

```c
// MAL — mirror assertion: la misma función computa los dos lados, siempre pasa
uint16_t esperado = endpointTripThreshold(950);
TEST_ASSERT_EQUAL_UINT16(esperado, endpointTripThreshold(950));

// BIEN — literal derivado a mano (950 * 88 / 100 = 836)
TEST_ASSERT_EQUAL_UINT16(836, endpointTripThreshold(950));
```

### Sin change detectors
Si sólo decisiones intencionales pueden hacer fallar el test — el valor de una
constante, el wording exacto de un mensaje, una estructura privada — dispara en
cada rediseño y duerme ante los bugs. Probá la **conducta que depende de la
decisión**, no la decisión:

```c
// MAL — cambia si alguien toca la constante, aunque el comportamiento esté bien
TEST_ASSERT_EQUAL(150, DEAD_TIME_MS);

// BIEN — un cambio de dirección respeta el dead-time antes de conmutar
// (ejercitar mover() / la lógica de dead-time y verificar que no conmuta antes)
```

### No testear `sizeof` de una copia
Testear una **copia** local de un struct no verifica el struct real. El guard
real de `Config` es el `static_assert(sizeof(Config) <= EE_NOMINAL_ADDR)` en
`main.cpp` (lo evalúa el build AVR). Si querés un test native del tamaño, tiene
que leer el `sizeof` **real** (vía un accessor testeable), no re-declarar el
struct. Si no se puede, sacá el test — el `static_assert` ya cubre eso.

> Deuda conocida: `test_endpoint_config_sizeof_and_eeprom_boundary` en
> `test/test_endpoint_limits.cpp` testea una copia. Conectarlo al `sizeof` real
> o eliminarlo en la próxima iteración que toque ese archivo.

### Behavior, not text
Un procedimiento (de banco, un script) se testea corriéndolo contra entradas
controladas y verificando **efectos observables** (voltaje en un pin, mensaje
serie, salida de `DBG`, exit code), nunca haciendo grep de su texto. La prosa
para humanos (`README`, `CHANGELOG`) no lleva test.

## 2. Ejercitá lo real

- La lógica pura de los headers (`signal_loss.h`, `pid_controller.h`,
  `endpoint_current.h`, escala de duty) se testea **directo**, sin mocks — para
  eso está separada de `<Arduino.h>`.
- Los mocks de `test/mock_arduino.*` (EEPROM, `analogRead`, `millis`, `Serial`)
  son para lo que no se puede correr en el host. **El mock no lleva asserts
  propios**: un assert sobre el mock pasa si el mock está y falla si no está —
  no dice nada del componente.
- Antes de mockear un método: listá sus side effects, mantené reales los que el
  test necesita, mockeá sólo lo lento/externo.

## 3. Mutation check (antes de cerrar la tanda)

Mutá mentalmente el código de producción; **al menos un test debe fallar** por
cada mutación realista:

- constante o argumento equivocado (88 → 80, 950 → 900, 200 ms → 20 ms)
- rama equivocada (`>=` → `>`, `&&` → `||`)
- side effect que falta (no resetear el guard en `detener()`)
- return vacío / por default
- falta validación para 0, vacío, fuera de rango, invertido

Una mutación que nada atrapa marca esa conducta como **desprotegida** — o el test
como tautológico.

## Warning signs

- Setup y assertion comparten el mismo objeto → igualdad garantizada.
- El test sólo puede fallar por un crash o un símbolo que falta.
- El test falla en cada cambio intencional, nunca en una rotura accidental.
- El esperado está escondido detrás de loops, builders o helpers.
- El test hace grep de código fuente / afirma que un símbolo removido sigue removido.
- El test existe "para cobertura", sin verificar ningún side effect ni resultado.
- El setup del mock es más de la mitad del test.
