# PIPELINE.md — protocolo de handoff entre herramientas

Para cambios **Architectural** en `src/` (ver el triage en `AGENTS.md §5`).
Los cambios **Bounded** (1 archivo, flujo que ya existe) se diseñan corto en el
chat y se implementan directo, sin pasar por acá. Los **Spike** no tocan código.

Disciplinas transversales obligatorias: `AGENTS.md §8` (evidencia antes de
afirmar, recepción de revisión sin complacencia, rulings not stalls, TDD para
lógica pura).

## Cadena

```
1. fw-planner   (agy · Gemini 3 Pro)      → diseña el plan (por tareas atómicas)
2. fw-coder     (opencode · DeepSeek)     → implementa tarea por tarea (TDD en lógica pura)
3. fw-reviewer  (agy · Gemini 3 Pro)      → auditoría línea por línea (1ª pasada, 3 severidades)
4. Claude Code                             → APRUEBA o rechaza (gate final)
5. fw-tester    (opencode · DeepSeek)     → tests Unity + procedimiento de HW
6. fw-documenter(opencode · DeepSeek)     → CHANGELOG.md + README + CALIBRACION_GUIA
7. finishing-a-development-branch (Claude) → suite entera + menú de integración
```

## Ledger — el mapa de recuperación

`fw-planner` crea `ai/shared/handoffs/<slug>.ledger.md` con la primera línea
`# Ledger — plan: ai/shared/handoffs/<slug>.plan.md`. **Todos** los que tocan el
pipeline escriben ahí:

- `Tarea N: completa (commits <base7>..<head7>, review limpia)` cuando cierra.
- `Ruling: <qué decidí> — <por qué> — <qué cuesta si está mal>` por cada decisión
  tomada sin poder consultar (ver `AGENTS.md §8.3`).
- `Tarea N: fix ronda R/5 (<X> atendidos, <Y> abiertos — <one-liners>; commits <a7>..<b7>)`.
- Hallazgos parqueados: `Tarea N: parked — <hallazgo> — Ruling: <por qué el código queda>`.

**Sobrevive a la compactación de contexto y a cambiar de sesión.** Después de una
compactación, confiar en el ledger + `git log` antes que en el recuerdo. Sin
ledger, se re-despacha trabajo ya hecho (el fallo más caro).

## Selección de modelo (regla: el tier más barato que sirve, turn-count > precio)

| Rol | Modelo | Por qué |
|---|---|---|
| `fw-planner`, `calibrator` | agy · Gemini 3 Pro | razonamiento, contexto grande |
| `fw-reviewer` | agy · Gemini 3 Pro | **nunca el más barato**; escalar al tamaño/riesgo del diff |
| `fw-coder` (plan con código completo) | opencode · deepseek-v4-pro | transcripción + test → tier barato alcanza |
| `fw-coder` (trabajando desde prosa) | agy · Gemini 3 Pro | mínimo mid-tier; DeepSeek-flash NUNCA para código |
| `fw-tester` | opencode · deepseek-v4-pro | |
| `fw-explorer`, `fw-documenter` | opencode · deepseek-v4-flash | mecánico |
| fix-loop rondas 4-5 | **un tier arriba** del que se atascó | fresh eyes + capacidad |

**Siempre especificar el modelo al despachar** (`--model` / `--agent`). Heredar el
del padre rompe el ahorro. DeepSeek se cuelga con prompts >~9 KB → `fw-coder` real
va a agy/Gemini si el brief es grande.

## Cómo se pasan el trabajo

No hay estado compartido en vivo. Handoff = **archivos en git**, nunca pegado en
el contexto de nadie.

1. **Rama:** `feat/<slug>` o `fix/<slug>`. Nunca `main`. Detectar aislamiento
   primero (`git rev-parse --show-toplevel`); no crear worktrees (contención de
   lock de opencode).

2. **Plan:** `fw-planner` escribe `ai/shared/handoffs/<slug>.plan.md` con:
   - **Header**: Goal (1 frase), Architecture (2-3 frases).
   - **Global Constraints** (bloque): los invariantes de `AGENTS.md §2` copiados
     **verbatim con sus valores exactos** (2048 B SRAM, 30720 B Flash, dead-time
     150 ms, PWM ≤ 25 kHz, `EE_NOMINAL_ADDR=64`, …). Cada tarea los hereda.
   - **Tareas atómicas** `## Tarea N: <nombre>` — cada una la unidad más chica que
     tiene su propio ciclo de test y merece el gate de un revisor. Con
     `Consumes:` / `Produces:` (firmas exactas `<cstdint>`), el **código completo**
     de cada test y de la implementación, cero placeholders. Auto-revisión al final.
   - Impacto RAM/Flash, Safe-States, plan de test, riesgos y alternativas.
   - También crea `<slug>.ledger.md`.

3. **Implementación:** por cada tarea, Claude corre `bin/handoff-section
   <slug>.plan.md N` y despacha `fw-coder` con **ese archivo** ("es tu requisito,
   valores verbatim"), no el plan entero, no resúmenes de tareas previas.
   `fw-coder`: para lógica pura de headers, transcribe el test → lo corre (**rojo**,
   por la razón esperada) → transcribe la implementación → lo corre (**verde**).
   Al terminar la tarea: `pio run -e nanoatmega328` + `pio test -e native`, pega la
   salida real en `ai/shared/handoffs/<slug>.impl.md`, anota la tarea en el ledger.

4. **Revisión (por tarea):** Claude corre `bin/review-package <BASE> <HEAD>`
   (BASE = commit antes de despachar `fw-coder`, **nunca `HEAD~1`**) y despacha
   `fw-reviewer` con **3 archivos**: el section-brief, el `<slug>.impl.md`, y el
   `review-*.diff`. Más el bloque **Global Constraints verbatim** como lente de
   atención. **No pre-juzgar**: nunca "no marques X", "a lo sumo Minor", "el plan
   eligió eso". `fw-reviewer` escribe `ai/shared/handoffs/<slug>.review.md`:
   - **Strengths** (`archivo:línea`, específico).
   - **Issues → Critical (must fix) / Important (should fix) / Minor (nice to have)**
     con `archivo:línea`, qué está mal, por qué importa, cómo se arregla.
   - **Assessment: ¿listo para merge? Sí | No | Con fixes** + 1-2 frases.
   `⚠️ No verificable desde el diff` = requisito en código sin cambios: Claude lo
   resuelve; si es gap real, entra al fix-loop.

5. **Fix-loop (acotado, 5 rondas máximo por tarea):** dispara con spec ❌, cualquier
   Critical/Important, o un `⚠️` confirmado. Una ronda = 1 dispatch de fix + 1
   re-review **scoped** (`bin/review-package <FIX_BASE> <HEAD>`; sólo verifica los
   hallazgos + rompeduras nuevas en el diff del fix). Minor → al ledger, no entran
   al loop.
   - Rondas 1-3: resumir el mismo `fw-coder`, hallazgos verbatim.
   - Rondas 4-5: `fw-coder` fresco, modelo **un tier arriba**, con el framing
     "un implementador anterior intentó esto N veces; ahora es tuyo".
   - Al tope: Claude adjudica cada hallazgo abierto (parkear con Ruling / arreglar
     los load-bearing y anotarlos). **Nunca una 6ª ronda.** Claude nunca arregla
     en su propia sesión (contamina contexto y saltea review).

6. **Gate final:** Claude lee plan + impl + review + ledger, hace su propia pasada
   sobre el diff completo (`bin/review-package $(git merge-base main HEAD) HEAD`) y
   decide. El veredicto de `fw-reviewer` es recomendación, no veto.

7. **Tests / docs:** con el OK de Claude, `fw-tester` (skill `writing-good-tests`:
   nombrar el break, literales hand-derived, mutation check) y `fw-documenter`
   (skill `changelog-conventions`).

8. **Cierre (`finishing-a-development-branch`):** Claude corre la **suite entera**
   sobre el árbol que se va a integrar (una corrida vieja sólo prueba su árbol),
   confirma la rama base, y presenta **exactamente**:
   ```
   1. Merge a <base> local
   2. Push y crear PR
   3. Dejar la rama como está
   ```
   y **espera**. La integración es decisión del usuario — no asumir merge. Discard
   sólo si el usuario lo pide con esa palabra. Antes de borrar, juntar todos los
   `Ruling:` del ledger en el mensaje final ("Rulings que tomé"), cada uno con qué
   cuesta si está mal.
9. Quien aprendió algo durable → entrada en `ai/shared/LEARNINGS.md`.

## Invocación (línea de comandos)

Correr siempre desde la raíz del repo.

```
# Planner / reviewer / calibrator  (agy · Gemini 3 Pro)
# --add-dir "$PWD"    : que headless vea .agents/ y pueda leer el repo
# --mode accept-edits : que headless pueda escribir su archivo de handoff
AGY="agy --add-dir $PWD --mode accept-edits"
$AGY --agent fw-planner  -p "Plan por tareas para: <descripción>. Slug: <slug>."
$AGY --agent fw-reviewer -p "Auditá la tarea <N> de <slug>. Archivos: <section>, <impl>, <review-diff>. Global Constraints: <...>. Escribí ai/shared/handoffs/<slug>.review.md"
$AGY --agent calibrator  -p "<consulta de calibración>"

# Coder / tester / explorer / documenter  (opencode)
# Antes de cada run: pkill -9 -f 'opencode run' ; verificar que no queda ninguno.
# NO correr dos opencode en paralelo sobre este repo (contención de lock -> cuelgue).
OC="opencode run --format json"
$OC --agent fw-coder     "Implementá ai/shared/handoffs/<slug>.section-N.md (tu requisito, valores verbatim)"
$OC --agent fw-tester    "Tests para <slug>"
$OC --agent fw-explorer  "¿Dónde está <cosa>?"
$OC --agent fw-documenter "Entrada de CHANGELOG para <slug>"
```

Despacho **paralelo** sólo para trabajo independiente sin estado compartido
(varias búsquedas `fw-explorer`, o `fw-documenter` sobre archivos distintos).
NUNCA para implementación (un solo ATmega328P: Timer1/ADC/SRAM acoplados).

`agy --add-dir "$PWD" agents` / `opencode agent list` listan los agentes.
Sin credencial de Anthropic: opencode corre en DeepSeek (`nvidia/...` fallback),
agy en Gemini 3 Pro.

`handoffs/` es scratch de trabajo (versionado para trazabilidad). No es
documentación de usuario. Helpers: `bin/review-package`, `bin/handoff-section`.
