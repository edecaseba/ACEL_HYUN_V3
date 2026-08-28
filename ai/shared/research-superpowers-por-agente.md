# Superpowers → nuestros agentes: qué sirve y cómo adaptarlo

Complementa `ai/shared/research-superpowers.md` (análisis por skill). Éste está
organizado **por agente y por herramienta**: para cada rol del pipeline, qué de
Superpowers aplica, dónde vive, esfuerzo, y si ya está hecho.

Leyenda: **[HECHO]** ya aplicado (commit `6e8be24`) · **[NUEVO]** propuesta de esta
revisión · **[NO]** no aplica a lo nuestro.

---

## 0. Herramientas — diferencias que condicionan todo

| | Claude Code | opencode (DeepSeek) | agy (Gemini 3 Pro) |
|---|---|---|---|
| Subagentes | `Task` nativo | `Task`/subagentes en TUI; headless flaky | `invoke_subagent` (`self` full / `research` read-only) |
| Lista de tareas | `TodoWrite` | `todowrite` | **NO hay tool de todo** → usar *task artifact* (checklist markdown vía `write_to_file`, `ArtifactType: "task"`) |
| Prompts grandes headless | OK | **se cuelga >~9 KB** | OK con `--add-dir` + `--mode accept-edits` |
| Shell headless | OK | OK (`--auto`) | **denegado** (`command` permission) → solo lee/escribe |
| Contexto | grande | mediano; DeepSeek lento en loops largos | grande |

Consecuencia práctica (regla de Superpowers *"turn count beats token price"* +
*Model Selection* de `subagent-driven-development`):
- **fw-coder / fw-tester**: cuando el plan trae el código completo → tarea de
  transcripción → modelo barato sirve. Cuando trabajan desde prosa → mínimo
  mid-tier. DeepSeek-flash **nunca** para escribir código.
- **fw-reviewer**: nunca el modelo más barato. Escalar al tamaño/riesgo del diff.
- **Siempre especificar el modelo al despachar** — heredar el del padre rompe
  todo el ahorro.

---

## 1. Claude Code (orquestador + gate final)

Es quien más gana. Nuestro pipeline es una versión artesanal de
`subagent-driven-development` (SDD) — conviene tomar sus mecanismos concretos.

### 1.1 [NUEVO] Ledger del pipeline — `subagent-driven-development`
**Qué:** un archivo `ai/shared/handoffs/<slug>.ledger.md` que registra, en orden,
cada decisión: `Ruling: <qué decidí> — <por qué> — <qué cuesta si está mal>`,
qué tareas están completas (con SHAs), y cada hallazgo parqueado. Es el mapa de
recuperación: sobrevive a la compactación de contexto y a cambiar de sesión/turno.
**Por qué a nosotros:** el handoff cruza invocaciones de herramientas y a veces
sesiones. Sin ledger, se re-despacha trabajo ya hecho (el fallo más caro que
documenta Superpowers).
**Dónde:** `ai/shared/PIPELINE.md` (protocolo) + un `<slug>.ledger.md` por cambio.
**Esfuerzo:** bajo.

### 1.2 [NUEVO] "Rulings, not stalls"
**Qué:** cuando un agente headless (que no puede preguntarle al usuario) topa con
una ambigüedad, **decide**, lo anota como `Ruling:` en el ledger, y sigue. Sólo
4 cosas lo frenan: operación irreversible/destructiva, acción de seguridad, efecto
fuera de la rama (merge/push a rama compartida/publish), o un plan tan roto que
todo camino es una adivinanza. Un ruling equivocado = rework que el usuario ve y
deshace; una sesión parada en una pregunta = el día perdido.
**Dónde:** `AGENTS.md §8` (nueva subsección) + prompts de `fw-coder`, `fw-reviewer`,
`calibrator`.
**Esfuerzo:** bajo.

### 1.3 [NUEVO] Task briefs — no dar el plan entero
**Qué:** al despachar `fw-coder`, extraer **sólo la tarea** a
`ai/shared/handoffs/<slug>.task-N.md` y pasar eso como "leé esto primero: son tus
requisitos, con los valores exactos verbatim". Los números/strings/firmas viven
sólo en el brief. Nunca hacer que un subagente lea el plan completo ni pegarle
resúmenes de tareas anteriores.
**Estado:** lo hacemos parcial (prompts enfocados). Formalizarlo.
**Esfuerzo:** bajo.

### 1.4 [NUEVO] "Artifacts as files, never paste"
**Qué:** todo lo que pegás en un prompt de despacho — y todo lo que el subagente
imprime de vuelta — queda residente en tu contexto para el resto de la sesión.
Handoff por archivo (diff → archivo, plan → archivo, review → archivo).
**Estado:** lo aprendimos a los golpes (buffering, `tail`, cuelgues). Ya está en
`LEARNINGS.md`; subirlo a `PIPELINE.md` como regla dura.
**Esfuerzo:** bajo (documental).

### 1.5 [NUEVO] `brainstorming` — triage Spike / Bounded / Architectural
**Qué:** antes de disparar el pipeline, clasificar en voz alta:
- **Spike** — pregunta de factibilidad; salida = respuesta, no código. Sin plan.
- **Bounded** — cambio acotado sobre código que ya existe en el repo (un flag, un
  fix de 1 archivo). Diseño corto **en el chat**, aprobación explícita, y se
  implementa directo — **sin `fw-planner`, sin `<slug>.plan.md`**.
- **Architectural** — toca máquinas de estado, etapa de potencia, pines, Safe
  State, EEPROM. Pipeline completo: `fw-planner` → `<slug>.plan.md` → …
**Gate duro:** ninguna acción de implementación antes de que el usuario (o Claude,
para cambios chicos) apruebe el intento. La ceremonia escala con la tarea; el
gate de aprobación no.
**Por qué:** hoy corremos las 6 etapas para todo. `current-endpoint-limits` era
architectural y estuvo bien; un ajuste de constante no lo es.
**Dónde:** `AGENTS.md §5` + `ai/shared/PIPELINE.md`.
**Esfuerzo:** bajo. (Era el ítem 6 del research anterior, quedó sin aplicar.)

### 1.6 [NUEVO] `finishing-a-development-branch` — el menú
**Qué:** al cerrar una rama: (1) correr la suite **entera** sobre el árbol que se
va a integrar (una corrida vieja sólo prueba el árbol que corrió); (2) confirmar
la rama base; (3) presentar exactamente 3 opciones — *merge local / push+PR /
dejar como está* — y **esperar**: la decisión de integración es del usuario, no
asumir merge; (4) limpiar. Discard sólo si el usuario lo pide con esa palabra.
**Estado:** lo hacemos informal. Formalizar el menú y el "no asumir merge".
**Esfuerzo:** bajo.

### 1.7 [HECHO] `systematic-debugging` + `root-cause-tracing` + `defense-in-depth`
Ya fusionado en `.claude/skills/motor-startup-diagnostics/SKILL.md` (§8 research).
Nota extra de `root-cause-tracing`: *instrumentar cada frontera entre capas, correr
UNA vez, ver dónde rompe, después arreglar en el origen* — es exactamente el patrón
del comando `DBG`. Mantenerlo.

### 1.8 [HECHO] `verification-before-completion`, SDO de `writing-skills`
Aplicados (§8.1 y las 5 `description` reescritas).

---

## 2. fw-planner  (agy · Gemini 3 Pro)

### 2.1 [HECHO] Estructura de `writing-plans`
`Consumes:`/`Produces:` con firmas exactas, cero placeholders, auto-revisión.
Aplicado en `.claude/agents/fw-planner.md` y `.agents/agents/fw-planner/agent.md`.

### 2.2 [NUEVO] "Plan Document Header" + "Global Constraints" de `writing-plans`
**Qué:** todo plan arranca con un header fijo: Goal (1 frase), Architecture (2-3
frases), y un bloque **Global Constraints** que copia **verbatim** los requisitos
de todo el proyecto que aplican a cada tarea — los invariantes de `AGENTS.md §2`
con sus valores exactos (2048 B SRAM, 30720 B Flash, dead-time 150 ms, PWM ≤25 kHz,
`EE_NOMINAL_ADDR=64`). El brief de cada tarea los hereda implícitamente, y son la
"lente de atención" que `fw-reviewer` recibe.
**Dónde:** prompts de `fw-planner`.
**Esfuerzo:** bajo.

### 2.3 [NUEVO] Task right-sizing
**Qué:** una tarea = la unidad más chica que tiene su propio ciclo de test y
merece el gate de un revisor fresco. Plegar setup/config/scaffolding en la tarea
cuyo entregable los necesita; partir sólo donde un revisor podría rechazar una
tarea y aprobar la de al lado.
**Dónde:** prompts de `fw-planner`.
**Esfuerzo:** bajo.

### 2.4 [NOTA] agy no tiene tool de todo
Si `fw-planner` (o cualquier agente agy) necesita trackear pasos, usa un **task
artifact** (checklist `.md` vía `write_to_file`), no `manage_task` (eso maneja
procesos). Ver `docs/superpowers-main/skills/using-superpowers/references/antigravity-tools.md`.

---

## 3. fw-coder  (opencode · DeepSeek  /  agy · Gemini de fallback)

### 3.1 [HECHO] `receiving-code-review` (anti-complacencia)
`AGENTS.md §8.2` + `.opencode/agent/fw-coder.md`. Sin "tenés razón"/"gracias";
verificar cada observación contra invariantes; objeción técnica si rompe una.

### 3.2 [NUEVO] TDD adaptado — de `test-driven-development`
**Qué se toma:**
- Para **lógica pura nueva en headers** (`endpoint_current.h`, `signal_loss.h`,
  `pid_controller.h`, escala de duty): **test primero, verlo fallar, código
  mínimo**. "Si no viste el test fallar, no sabés si prueba lo correcto."
- **Mutation check antes de cerrar**: mutar mentalmente cada constante/rama/side
  effect; al menos un test debe fallar por cada mutación realista.
**Qué se descarta:** TDD dogmático sobre registros AVR (`TCCR1A`, `OCR1A`, pinMode,
init de periféricos) — eso se valida con `pio run` estricto + revisión estática +
banco. No hay forma de "test rojo primero" para escribir en `TCCR1B`.
**Cómo encaja con el pipeline async:** `fw-planner` ya pone el código de test
completo en el plan (`writing-plans`), así que `fw-coder` transcribe test → corre
(rojo) → transcribe implementación → corre (verde). El "verlo fallar" es un paso
del brief, no una negociación.
**Dónde:** `.opencode/agent/fw-coder.md` + `.claude/agents/fw-coder.md` + skill
`pio-workflow` (agregar "corré el test nuevo ANTES de implementar y confirmá que
falla por la razón esperada").
**Esfuerzo:** medio (cambia el orden de trabajo de fw-coder).

### 3.3 [NUEVO] "Rulings, not stalls" (ver 1.2)
`fw-coder` headless no puede preguntar. Ante ambigüedad del brief: decidir, anotar
`Ruling:` en `<slug>.ledger.md`, seguir. Freno sólo por las 4 causas.

### 3.4 [HECHO] `verification-before-completion`
Pegar la salida real de `pio run` y `pio test`, no afirmar.

---

## 4. fw-reviewer  (agy · Gemini 3 Pro)

### 4.1 [NUEVO] Formato de salida de `code-reviewer.md`
**Qué:** el `<slug>.review.md` sigue el formato del template de Superpowers:
- **Strengths** (específico, con `archivo:línea`) — reconocer lo bien hecho ayuda
  a que el implementador confíe en el resto.
- **Issues → Critical (must fix) / Important (should fix) / Minor (nice to have)**,
  cada uno con `archivo:línea`, qué está mal, por qué importa, cómo arreglarlo.
- **Assessment: Ready to merge? Yes | No | With fixes** + 1-2 frases.
**Estado:** nuestro `review.md` de `current-endpoint-limits` ya se parece; adoptar
el formato exacto y las **3 severidades** (hoy es binario APROBADO/RECHAZADO).
**Dónde:** `.agents/agents/fw-reviewer/agent.md`.
**Esfuerzo:** bajo.

### 4.2 [NUEVO] Reglas de `subagent-driven-development` para el que despacha la review
Cuando Claude despacha `fw-reviewer`:
- Pasarle **3 archivos**: el brief de la tarea, el `<slug>.impl.md`, y el diff
  empaquetado (`git log --oneline` + `git diff --stat` + `git diff -U10` → un
  archivo). El diff nunca entra al contexto de Claude.
- Pasarle el bloque **Global Constraints** verbatim como lente de atención.
- **No pre-juzgar**: nunca "no marques X", "a lo sumo Minor", "el plan eligió eso".
  Si creés que un hallazgo sería falso positivo, dejá que lo levante y se
  adjudica en el loop. Si el prompt dice "don't flag" — pará, estás pre-juzgando.
- No pedirle que re-corra tests que `fw-coder` ya corrió sobre el mismo código.
**Dónde:** `ai/shared/PIPELINE.md` (paso 3).
**Esfuerzo:** bajo.

### 4.3 [NUEVO] Fix loop acotado (5 rondas + escalada) — `subagent-driven-development`
**Qué:** si `fw-reviewer` rechaza: ronda de fix = 1 dispatch de fix + 1 re-review
**scoped** (sólo verifica los hallazgos + rompeduras nuevas en el diff del fix).
Máximo **5 rondas**. Rondas 1-3: resumir el mismo `fw-coder`. Rondas 4-5:
`fw-coder` fresco en un modelo **un tier más capaz** (p.ej. de DeepSeek a agy/
Gemini, o Claude). Al llegar al tope: Claude adjudica cada hallazgo abierto
(parkear con ruling / arreglar los load-bearing) — nunca una 6ª ronda.
**Por qué:** hoy no tenemos un límite explícito; un loop que no converge en 3
resúmenes casi siempre es problema de arquitectura, no de hipótesis.
**Dónde:** `ai/shared/PIPELINE.md`.
**Esfuerzo:** medio.

### 4.4 [YA ERA ASÍ] `fw-reviewer` no es veto
El veredicto es recomendación; el gate final es Claude. Coincide con SDD
("per-task review is a gate, the broad review happens once at the end" — acá el
"broad review" es Claude).

---

## 5. fw-tester  (opencode · DeepSeek)

### 5.1 [NUEVO] `writing-good-tests` — completo, es el de mayor impacto para este rol
- **Nombrá el break**: antes de escribir el cuerpo, decir qué cambio de producción
  haría fallar el test — y si ese cambio es un bug o una decisión. Si sólo lo
  hacen fallar decisiones intencionales (`expect(MAX_RETRIES).toBe(5)`) → es un
  *change detector*: probá la conducta que depende de la decisión, no la constante.
- **Valor esperado derivado a mano**: literales / fixtures hand-checked. Nunca
  `expected = mismaFunción(input)` (mirror assertion, siempre pasa).
- **No `sizeof` de una copia**: nuestro `test_endpoint_config_sizeof_and_eeprom_boundary`
  testea una **copia** de `Config`, no la real → exactamente lo que este skill
  llama warning sign. El guard real es el `static_assert` en `main.cpp`. Ese test
  o se conecta a `sizeof(Config)` real (vía un accessor testeable) o se saca.
- **Mutation check** antes de cerrar (ver 3.2).
- **Ejercitar lo real**: sin mocks salvo lo lento/externo; el mock no lleva
  asserts propios.
**Dónde:** `.claude/skills/` — **skill nueva `writing-good-tests`** (portada y
adaptada a Unity/`test/mock_arduino.*`), o sección en `pio-workflow`.
**Esfuerzo:** medio (skill nueva) / bajo (sección).

### 5.2 [HECHO parcial] TDD Red-Green
Ver 3.2 — aplica igual a `fw-tester` cuando agrega casos para lógica existente.

### 5.3 [YA LO HACEMOS] Procedimiento de HW
El `<slug>.hwtest.md` (lo escribí para `current-endpoint-limits`) es el entregable
de este rol. `writing-good-tests` § "Behavior, not text": el procedimiento de banco
prueba **efectos observables** (voltaje en D8, mensajes serie, `DBG`), no "el
código dice X". Ya está así.

---

## 6. fw-explorer  (opencode · DeepSeek-flash)

Rol chico. Casi nada de Superpowers aplica (no diseña, no juzga).

### 6.1 [NUEVO menor] `dispatching-parallel-agents` — sólo para búsquedas independientes
Si hay 3+ búsquedas **independientes** (distinto símbolo, distinto subsistema, sin
estado compartido), Claude puede despachar varios `fw-explorer` en el mismo turno.
NO para investigación exploratoria ni cuando una búsqueda informa a la otra.
**Esfuerzo:** nulo (es una forma de invocar).

### 6.2 [YA ES ASÍ] Prompt de agente de `dispatching-parallel-agents`
"Focused / self-contained / specific about output" + "Return: summary of what you
found". El `.opencode/agent/fw-explorer.md` ya dice "devolver rápido y conciso,
rutas `archivo:línea`".

---

## 7. fw-documenter  (opencode · DeepSeek-flash)

### 7.1 [HECHO] `changelog-conventions` skill
Ya existe. `verification-before-completion` aplica: los números de RAM/Flash y el
conteo de tests salen de la salida real de `pio`, no inventados.

### 7.2 [NUEVO menor] `dispatching-parallel-agents`
`CHANGELOG.md`, `README.md` y `CALIBRACION_GUIA.md` son ediciones **independientes**
(archivos distintos, sin estado compartido) → se pueden repartir. En la práctica
son chicas y las hace un solo `fw-documenter`; sólo vale si son grandes.

### 7.3 [NUEVO] `writing-good-tests` § "Behavior, not text" — para docs de agentes
No aplica a `CHANGELOG`/`README` (prosa para humanos, no llevan test). Sí aplica si
alguna vez escribimos un doc que **instruye a un agente** (un prompt, una skill):
se testea por la conducta del agente que lo consume, no por grep del texto.

---

## 8. calibrator  (agy · Gemini 3 Pro)

### 8.1 [NUEVO] `systematic-debugging` + `defense-in-depth`
Ya está en `motor-startup-diagnostics` (§8 research), pero `calibrator` debería
cargarla explícitamente: varias fallas de calibración terminaron siendo problemas
de EEPROM/sensor. El modelo de 4 capas aplica a validar una rutina de calibración
nueva (entrada: rango ADC; control: límites software; guardas: timeout de búsqueda
+ `oc_isCalibrated()`; forense: mensajes serie).
**Dónde:** `.agents/agents/calibrator/agent.md` (agregar "cargá
`motor-startup-diagnostics`").
**Esfuerzo:** bajo.

### 8.2 [NUEVO] `writing-plans` "no placeholders"
Si `calibrator` entrega un procedimiento, mismo criterio que `fw-planner`: pasos
exactos, valores concretos, cero "ajustar según corresponda".
**Esfuerzo:** bajo.

### 8.3 [NOTA] task artifact (ver 2.4) para procedimientos multi-paso.

---

## 9. Lo que NO adoptamos (y por qué)

| Skill / parte | Motivo |
|---|---|
| `using-git-worktrees` (worktrees automáticos) | Contención de lock del shadow-git de opencode + `opencode.db` de 7.7 GB (hallazgo propio, `LEARNINGS.md`). Operamos sobre ramas `feat/<slug>` en un solo checkout. Sólo tomamos la regla "detectar aislamiento / nunca empezar en `main`". |
| `dispatching-parallel-agents` para **implementación** | Un único ATmega328P: Timer1, ADC, 2 KB SRAM fuertemente acoplados. Paralelizar implementaciones = conflictos de estado. Sólo sirve para búsquedas/docs independientes. |
| `executing-plans` (batch en la misma sesión con checkpoints) | Nuestro pipeline es async, desacoplado por archivos de handoff entre herramientas. `subagent-driven-development` es el molde correcto, no éste. |
| Visual Companion (`brainstorming/visual-companion.md`) | Servidor Node para maquetas web. Firmware sin UI. |
| Auto-merge de `finishing-a-development-branch` | Código de seguridad para maquinaria pesada: ningún agente mergea a `main` solo. Tomamos el **menú** y el "confirmar base", no el automatismo. |
| Plugins JS / hooks de sesión de Superpowers (`.opencode/plugins/superpowers.js`, `hooks/hooks.json`) | No queremos runtime Node headless ni riesgo de hook colgado en modo no interactivo. Mantenemos el esquema declarativo (`.claude/skills/` proyectado vía `opencode.jsonc` + `.agents/skills.json`). Tomamos sólo la **estructura interna** de los `SKILL.md` (tablas de Red Flags / anti-racionalización). |
| Bootstrap `<EXTREMELY-IMPORTANT>` de `using-superpowers` | En CLI/headless el contexto se inyecta por `AGENTS.md` / `GEMINI.md` / prompt de agente. Ya cada agente dice "cargá la skill X antes de …". No necesitamos el preámbulo agresivo. |
| Rutas `docs/superpowers/specs/` y `docs/superpowers/plans/` | Usamos `ai/shared/handoffs/<slug>.{plan,impl,review,hwtest,ledger}.md`. |

---

## 10bis. Los "plugins" y "herramientas" de superpowers-main — qué son de verdad

### Plugins (9 directorios: `.claude-plugin`, `.codex-plugin`, `.cursor-plugin`, `.devin-plugin`, `.hermes-plugin`, `.kimi-plugin`, `.pi`, `.agents/plugins`, `gemini-extension.json`)

**No agregan herramientas ni capacidades.** Son **manifiestos de empaquetado, uno
por harness**. Cada uno hace lo mismo: (1) apuntar el harness a la carpeta
`skills/`, (2) inyectar el bootstrap "usá skills antes de actuar". Ejemplos:
- `.claude-plugin/plugin.json` = 20 líneas de metadata (para `/plugin install superpowers`).
- `.opencode/plugins/superpowers.js` = ~60 líneas de glue (parser de frontmatter
  + registro del path de skills vía config hook).
- `.pi/extensions/superpowers.ts`, `.codex-plugin/`, etc. = lo mismo por harness.
- `hooks/hooks.json` = un solo hook `SessionStart` que corre el bootstrap.

**Para nosotros:** ya tenemos el equivalente y mejor para nuestro caso — skills
declarativas en `.claude/skills/` proyectadas vía `opencode.jsonc` (`skills.paths`)
y `.agents/skills.json`. Sin runtime Node headless, sin riesgo de hook colgado.
**No se adopta nada de acá.** (Confirmado: `agy --add-dir "$PWD" agents` y
`opencode agent list` ven las skills.)

### Scripts (`scripts/` + los de cada skill)

| Script | Qué hace | ¿Nos sirve? |
|---|---|---|
| `scripts/bump-version.sh`, `package-codex-plugin.sh`, `sync-to-codex-plugin.sh` | Release/publishing del repo Superpowers a los marketplaces | **NO** — su tooling interno |
| `scripts/lint-shell.sh` | Wrapper de ShellCheck + shfmt | **NO** — casi no tenemos shell |
| `skills/writing-skills/render-graphs.js` | Renderiza los grafos `dot` de las skills a PNG | **NO** — cosmético |
| `skills/brainstorming/scripts/{helper.js,start-server.sh,stop-server.sh}` | Servidor web del Visual Companion | **NO** — firmware sin UI |
| `skills/systematic-debugging/find-polluter.sh` | Bisecta qué test ensucia estado global (crea un archivo/`.git`, etc.) | **Concepto sí, script no** — es `npm test`-shaped. Si alguna vez un test Unity deja el mock de EEPROM sucio y otro falla por orden, reimplementar ~15 líneas para `pio test`. Baja prioridad (tests chicos y casi todos puros). |
| **`skills/subagent-driven-development/scripts/sdd-workspace`** | Dir gitignoreado de scratch por plan | Parcial — nosotros usamos `ai/shared/handoffs/` **commiteado a propósito** (trazabilidad). Diferencia deliberada. |
| **`skills/subagent-driven-development/scripts/task-brief`** | `awk` que extrae "## Task N" del plan a su archivo → el implementador lee sólo su tarea, nunca el plan entero, y no pasa por el contexto del orquestador | **SÍ, reimplementado** → `bin/handoff-section PLAN N` (adaptado a nuestras secciones "## N. Título") |
| **`skills/subagent-driven-development/scripts/review-package`** | `git log --oneline` + `git diff --stat` + `git diff -U10` del rango → un archivo que el revisor lee en una llamada; el diff no entra al contexto de Claude | **SÍ, reimplementado** → `bin/review-package BASE HEAD` |

**Creados esta revisión** (probados, `chmod +x`):
- `bin/review-package BASE HEAD [OUT]` — default `ai/shared/handoffs/review-<b7>..<h7>.diff`.
  Uso típico: `bin/review-package "$(git merge-base main HEAD)" HEAD`, y se le pasa
  el path a `fw-reviewer`. Ataca directo el problema de contexto que tuvimos esta
  sesión (pegar diffs, buffering, `tail`).
- `bin/handoff-section PLAN_FILE N [OUT]` — extrae la sección N del plan. Útil de
  lleno cuando `fw-planner` produzca planes por tareas atómicas (ítem 2.2/2.3).

Ni los scripts ni `bin/` dependen de nada externo (bash + git + awk).

---

## 11. Plan de adopción priorizado — **TODO APLICADO** (commit posterior a `b664b87`)

| # | Ítem | Dónde quedó | Estado |
|---|---|---|---|
| 1 | Ledger `<slug>.ledger.md` + "Rulings, not stalls" | `AGENTS.md §8.3`, `PIPELINE.md` (sección Ledger), prompts de fw-planner (lo crea), fw-coder | ✅ |
| 2 | Triage Spike/Bounded/Architectural | `AGENTS.md §5`, `CLAUDE.md`, `PIPELINE.md` | ✅ |
| 3 | `writing-good-tests` (mutation check, nombrar el break, no mirror assertions, no `sizeof` de copia) | **skill nueva** `.claude/skills/writing-good-tests/SKILL.md`; prompts de fw-tester (ambos); `AGENTS.md §7`/§8.4 | ✅ |
| 4 | Formato `code-reviewer.md` (Strengths + 3 severidades + Assessment) + reglas de despacho | `.claude/agents/fw-reviewer.md`, `.agents/agents/fw-reviewer/agent.md`, `PIPELINE.md` paso 4 | ✅ |
| 5 | Fix-loop 5 rondas + escalada de modelo | `PIPELINE.md` paso 5 | ✅ |
| 6 | TDD Red-Green para lógica pura de headers | `AGENTS.md §8.4`, `pio-workflow/SKILL.md`, prompts de fw-coder (ambos) | ✅ |
| 7 | Header de plan + Global Constraints verbatim | prompts de fw-planner (ambos), `PIPELINE.md` paso 2 | ✅ |
| 8 | Menú de `finishing-a-development-branch` | `PIPELINE.md` paso 8, `CLAUDE.md` | ✅ |
| 9 | calibrator carga `motor-startup-diagnostics`; task artifacts en agy | `.claude/agents/calibrator.md`, `.agents/agents/calibrator/agent.md` | ✅ |
| 10 | Model Selection explícito por rol | `AGENTS.md §4`, `PIPELINE.md` (tabla de selección de modelo) | ✅ |

**Deuda registrada** (no bloqueante): `test_endpoint_config_sizeof_and_eeprom_boundary`
testea una copia del struct — conectarlo al `sizeof(Config)` real o eliminarlo en
la próxima iteración que toque `test/test_endpoint_limits.cpp`. Anotado en la skill
`writing-good-tests` y en el prompt de fw-tester.
