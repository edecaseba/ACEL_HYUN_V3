# LEARNINGS.md — conocimiento compartido entre herramientas

Log append-only de hallazgos durables. Lo leen y lo escriben **todos** los agentes
(opencode/DeepSeek, agy/Gemini, Claude Code), sin importar el modelo.

## Reglas

- Leer este archivo **al empezar** cualquier tarea.
- **Al terminar**, si aprendiste algo que le sirve a un agente futuro, agregá una
  entrada al final con este formato. No editar ni borrar entradas viejas salvo
  que se demuestren falsas (en ese caso, marcarlas `[OBSOLETO: <motivo>]`, no borrar).
- Una entrada = un hallazgo. Castellano, concreto, con el "por qué".
- No poner acá lo que ya vive en el código, en `CHANGELOG.md`, en `hardware_target.json`
  o en una skill.

## Formato de entrada

```
### YYYY-MM-DD — <título corto>
**Herramienta/modelo:** <opencode/deepseek-v4-pro | agy/gemini-3-pro | claude>
**Contexto:** qué se estaba haciendo.
**Hallazgo:** el hecho, con datos.
**Cómo aplicarlo:** qué hacer distinto la próxima vez.
**Ver también:** archivos, funciones, entradas relacionadas.
```

---

## Entradas

### 2026-08-28 — Arranque del log compartido multi-herramienta
**Herramienta/modelo:** claude
**Contexto:** se montó el reparto de agentes entre opencode (DeepSeek) y agy
(Gemini Pro) para bajar el gasto de tokens de Claude.
**Hallazgo:** ninguna de las tres herramientas comparte memoria con las otras.
Este archivo es el único canal de conocimiento común.
**Cómo aplicarlo:** todo agente lee esto al empezar y agrega hallazgos al terminar.
Claude sincroniza lo relevante con su memoria propia.
**Ver también:** `AGENTS.md` §6, `ai/shared/PIPELINE.md`.

<!-- Nuevas entradas debajo de esta línea -->

### 2026-08-28 — Proveedores: sin Anthropic; DeepSeek se cuelga con prompts grandes
**Herramienta/modelo:** claude
**Contexto:** primer intento de correr el pipeline real (feature current-endpoint-limits).
**Hallazgo:**
- La credencial de Anthropic en opencode daba **401 "API key is invalid"**. Se
  eliminó (`opencode auth logout anthropic`). Proveedores activos en opencode:
  Google, OpenCode Zen, Nvidia, DeepSeek.
- `opencode + deepseek-v4-pro` responde al instante con prompts chicos pero **se
  cuelga indefinido con prompts grandes** (~9 KB probado). Una tarea de firmware
  real ES un prompt grande → `fw-coder` no pudo avanzar. `nvidia/deepseek-ai/
  deepseek-v4-pro` con prompt grande también dio error en una prueba rápida.
**Cómo aplicarlo:**
- `fw-reviewer` volvió a **agy/Gemini 3 Pro** (lee mucho código, headless estable).
- `fw-coder`/`fw-tester` siguen en DeepSeek; si se cuelgan, probar Nvidia
  (`opencode run --model nvidia/deepseek-ai/deepseek-v4-pro ...` o
  `nvidia/meta/llama-3.3-70b-instruct`) o partir la tarea en trozos chicos.
- Ningún agente corre en modelos Claude salvo Claude Code.
**Ver también:** entradas de agy headless y de opencode zombis, `AGENTS.md` §4.

### 2026-08-28 — opencode headless: se cuelga si hay procesos opencode zombis
**Herramienta/modelo:** claude
**Contexto:** primeras corridas de `fw-coder` (opencode/DeepSeek) para el cambio
current-endpoint-limits: 3 intentos, cada uno 25+ min, cero archivos, cero stdout.
**Hallazgo:** `opencode run` escribe en `/tmp` al instante pero se **cuelga
indefinidamente al escribir dentro del repo** cuando hay **más de un proceso
`opencode` vivo a la vez** (restos de corridas anteriores mal terminadas). Cada
`opencode run` toca un shadow-git de undo en
`~/.local/share/opencode/snapshot/<projectID>/` y la DB SQLite global
(`~/.local/share/opencode/opencode.db`, acá ~7.7 GB con WAL). Dos procesos =
contención de lock = uno queda esperando para siempre, sin emitir ni el primer
evento. Con un solo proceso limpio, la misma escritura tarda ~5 s.
**Cómo aplicarlo:** antes de lanzar un `opencode run`, matar cualquier resto:
`pkill -9 -f 'opencode run'` y verificar `pgrep -af 'opencode run'` vacío. No
lanzar dos agentes opencode en paralelo sobre este repo. Si un run se cuelga,
matarlo Y a sus hijos antes de reintentar. Usar `--format json` (el modo
formateado bufferiza sin TTY). No pasar la salida por `tail` en el mismo comando:
redirigir a archivo.
**Ver también:** `ai/shared/PIPELINE.md`, entrada de agy headless de arriba.

### 2026-08-28 — agy headless: permisos de lectura y escritura
**Herramienta/modelo:** claude
**Contexto:** primera corrida del pipeline; `fw-planner` (agy) no pudo escribir
el plan en `ai/shared/handoffs/`.
**Hallazgo:**
- Sin `--add-dir "$PWD"`, agy `-p` auto-deniega hasta `read_file`. Con
  `--add-dir "$PWD"` lee y hace `grep` sin problema.
- En modo default, agy `-p` auto-deniega `write_file` ("permission that headless
  mode cannot prompt for").
- **`agy --mode accept-edits` SÍ permite escribir archivos en headless** (probado:
  escribió un archivo de test ok). Sigue pidiendo permiso para comandos de shell
  (que headless deniega), así que los roles agy no deben depender de Bash.
**Cómo aplicarlo:** invocar los agentes agy siempre con
`agy --add-dir "$PWD" --mode accept-edits --agent <nombre> -p "..."`. Así el
planner/reviewer pueden escribir su propio `ai/shared/handoffs/<slug>.*.md`.
Igual: al capturar stdout de agy NO pasarlo por `tail`/`head` (redirigir todo a
un archivo `> raw 2>&1`).
**Ver también:** `ai/shared/PIPELINE.md`, `AGENTS.md` §5.
