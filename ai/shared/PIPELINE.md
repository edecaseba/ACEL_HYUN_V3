# PIPELINE.md — protocolo de handoff entre herramientas

Para cambios **no triviales** en `src/`. Preguntas, exploración y hotfixes de
emergencia no pasan por acá (ver `AGENTS.md` §5).

## Cadena

```
1. fw-planner   (agy · Gemini Pro)        → diseña el plan
2. fw-coder     (opencode · DeepSeek)     → implementa el plan
3. fw-reviewer  (agy · Gemini 3 Pro)      → auditoría línea por línea (1ª pasada)
4. Claude Code                             → APRUEBA o rechaza (gate final)
5. fw-tester    (opencode · DeepSeek)     → tests Unity + procedimiento de HW
6. fw-documenter(opencode · DeepSeek)     → CHANGELOG.md
```

## Cómo se pasan el trabajo

No hay estado compartido en vivo. El handoff es **archivos en git + el prompt de
la siguiente etapa**.

1. **Rama:** todo el pipeline corre sobre una rama `feat/<slug>` o `fix/<slug>`.
   Nunca sobre `main`.
2. **Plan:** `fw-planner` escribe el plan en `ai/shared/handoffs/<slug>.plan.md`
   (topología del cambio, impacto RAM/Flash, Safe-States, invariantes en juego,
   plan de test). Para que agy pueda escribir en headless hay que invocarlo con
   `--mode accept-edits` (ver comando abajo). Ese archivo es la entrada de
   `fw-coder`. Si igual capturás su stdout, redirigilo con `> raw 2>&1`, nunca
   por `tail`.
3. **Implementación:** `fw-coder` implementa, compila (`pio run -e nanoatmega328`)
   y corre `pio test -e native`. Deja los dos resultados (RAM/Flash + verde/rojo)
   en `ai/shared/handoffs/<slug>.impl.md` junto con la lista de archivos tocados.
4. **Revisión:** `fw-reviewer` audita contra `embedded-safety-rules` +
   `ibt2-bts7960` + `motor-startup-diagnostics` y escribe veredicto
   (`APROBADO` / `RECHAZADO` con `archivo:línea`) en
   `ai/shared/handoffs/<slug>.review.md`.
5. **Gate:** Claude lee plan + impl + review, hace su propia pasada sobre el diff
   y decide. Si rechaza, vuelve a `fw-coder` con la lista de correcciones.
6. **Tests / docs:** recién con el OK de Claude, `fw-tester` y luego
   `fw-documenter`.
7. **Cierre:** quien haya aprendido algo durable agrega entrada a
   `ai/shared/LEARNINGS.md`. Merge a `main` lo hace el usuario o Claude.

## Invocación (línea de comandos)

Correr siempre desde la raíz del repo (`.../ACEL_HYUN_V3/ACEL_HYUN_V3`).

```
# Planner / reviewer / calibrator  (agy · Gemini 3 Pro)
# --add-dir "$PWD"    : que headless vea .agents/ y pueda leer el repo
# --mode accept-edits : que headless pueda escribir su archivo de handoff
AGY="agy --add-dir $PWD --mode accept-edits"
$AGY --agent fw-planner  -p "Plan para: <descripción>. Slug: <slug>."
$AGY --agent fw-reviewer -p "Auditá el cambio <slug> contra su plan. Escribí el veredicto en ai/shared/handoffs/<slug>.review.md"
$AGY --agent calibrator  -p "<consulta de calibración>"

# Coder / tester / explorer / documenter  (opencode · DeepSeek)
# Antes de cada run: pkill -9 -f 'opencode run' ; verificar que no queda ninguno.
# NO correr dos opencode en paralelo sobre este repo (contención de lock -> cuelgue).
OC="opencode run --format json"
$OC --agent fw-coder     "Implementá ai/shared/handoffs/<slug>.plan.md"
$OC --agent fw-tester    "Tests para el cambio <slug>"
$OC --agent fw-explorer  "¿Dónde está <cosa>?"
$OC --agent fw-documenter "Entrada de CHANGELOG para <slug>"
```

`agy --add-dir "$PWD" agents` / `opencode agent list` listan los agentes.
No hay credencial de Anthropic: los agentes de opencode corren en DeepSeek
(`nvidia/...` como fallback), los de agy en Gemini 3 Pro.

`handoffs/` es scratch de trabajo: se puede versionar para trazabilidad o
limpiar al mergear. No es documentación de usuario.
