---
name: changelog-conventions
description: >-
  Usar al cerrar cualquier cambio que haya tocado src/ o test/ en ACEL_HYUN_V3, al
  preparar o revisar una entrada de CHANGELOG.md, o al subir el número de versión.
---

# Convenciones de CHANGELOG.md — ACEL_HYUN_V3

`CHANGELOG.md` es el historial técnico versión a versión. La entrada nueva va
**arriba de todo**, justo debajo del título `# CHANGELOG — ACEL_HYUN_V3`.

## Versionado

`vMAJOR.MINOR.PATCH`. En la práctica el proyecto avanza el último número en cada
cambio (`v2.0.26` → `v2.0.27`). Un fix y una feature chica suben PATCH. Reservar
MINOR para cambios de arquitectura o de interfaz serie.

## Estructura de una entrada

```markdown
## vX.Y.Z — YYYY-MM-DD
### <Tipo>: <título corto y concreto de qué cambió y por qué importa>
- ✅ **`símbolo/archivo` (nuevo|cambiado)**: qué se hizo y **la causa raíz o el
  razonamiento**, con números concretos (valores ADC, duty real, direcciones
  EEPROM, bytes de RAM/Flash). Frases completas, no bullets telegráficos.
- ⚠️ **Regresión / riesgo**: si el cambio corrige algo que se introdujo antes,
  decir en qué versión y por qué no se detectó.
- ✅ **Tests nuevos (N)**: qué casos se agregaron a `test/`.
- ✅ **Verificación**: `pio run -e nanoatmega328` limpio con `-Werror`
  (RAM XX.X%, Flash XX.X%). `pio test -e native`: N/N PASS.
- ⏳ **Pendiente / sin cerrar**: lo que queda, con puntero a `PENDIENTES.md` si aplica.
```

### `<Tipo>` habituales
`Fix crítico`, `Fix de seguridad`, `Fix`, `Feature`, `Mejora`, `Refactor`, `Docs`.

### Marcadores de estado
- `✅` hecho y verificado
- `⚠️` regresión, riesgo o advertencia
- `⏳` pendiente / pausado / sin validar en hardware

## Reglas de estilo

- Castellano, técnico, directo.
- Cada punto se sostiene solo: alguien que lee la entrada sin ver el diff tiene
  que entender **qué cambió, por qué, y cómo se verificó**.
- La línea de **Verificación con los números de RAM/Flash y el conteo de tests
  es obligatoria** en toda entrada que toque `src/` o `test/`. Sacar esos números
  de la salida real de `pio`, no inventarlos.
- Si el cambio quedó validado solo en build+tests y no en hardware real, decirlo
  con `⏳` explícito.
- No romper el formato de las entradas viejas ni reordenarlas.
