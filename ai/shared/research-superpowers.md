# Investigación: Adopción y Adaptación de Superpowers para ACEL_HYUN_V3

Este documento analiza la metodología, herramientas y biblioteca de skills de **Superpowers** (Prime Radiant / Jesse Vincent) frente al entorno de desarrollo y firmware de seguridad funcional de **ACEL_HYUN_V3** (Arduino Nano ATmega328P, PlatformIO, puente H BTS7960, pipeline multi-herramienta agy/opencode/Claude).

---

## A. Qué es Superpowers y su modelo operativo

Superpowers es un framework metodológico y biblioteca de skills composables diseñado para gobernar el comportamiento de agentes de código (Claude Code, Antigravity/agy, OpenCode, Codex, Gemini CLI, etc.).

### Principios del modelo operativo
1. **Inyección de Bootstrap obligatorio (`using-superpowers`):** Al inicio de cada sesión se inyecta un preámbulo con etiquetas `<EXTREMELY_IMPORTANT>` que prohíbe al agente escribir código o responder preguntas sin consultar e invocar skills pertinentes primero.
2. **Puertas duras (*Hard Gates*) y leyes de hierro (*Iron Laws*):**
   - *Brainstorming & Design:* Prohíbe implementar sin antes acordar diseño y alcance con el usuario.
   - *Writing Plans:* Divide el trabajo en tareas atómicas (2 a 5 min) con rutas de archivo exactas, código completo, interfaces `Consumes/Produces` y cero *placeholders* ("TODO", "TBD").
   - *Test-Driven Development (TDD):* Ley de hierro: "No hay código de producción sin un test fallando antes (*Red-Green-Refactor*)". Código escrito antes del test se elimina.
   - *Verification Before Completion:* Prohíbe afirmar que algo funciona o está terminado sin evidencia fresca de ejecución de comandos (código de salida 0, 0 fallos).
3. **Blindaje cognitivo (*Anti-Rationalization*):** Cada skill incluye tablas de "Red Flags" y excusas comunes ("es un cambio simple", "los tests los agrego después", "el linter pasó") con respuestas categóricas para evitar que los LLMs tomen atajos.
4. **Desacoplamiento Acción-Herramienta:** El cuerpo de las skills describe *acciones abstractas* ("read a file", "dispatch a subagent", "invoke a skill") y delega en tablas de mapeo por entorno (`references/*-tools.md` o plugins in-process).

---

## B. Tabla de evaluación de skills de Superpowers

| Skill | Qué hace | ¿Aplica a ACEL_HYUN_V3? | Justificación (1 línea) |
|---|---|---|---|
| [`using-superpowers`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/docs/superpowers-main/skills/using-superpowers/SKILL.md) | Bootstrap de sesión que fuerza la búsqueda e invocación de skills antes de actuar. | **Parcial** | En CLI/headless inyectamos contexto vía `AGENTS.md`/prompts; las tablas de "Red Flags" sí son útiles. |
| [`brainstorming`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/docs/superpowers-main/skills/brainstorming/SKILL.md) | Refina ideas mediante diálogo Socrático; clasifica en Spike / Bounded / Architectural; gate de aprobación. | **Sí** | Estandariza la entrada a `fw-planner` y define cuándo un cambio requiere plan formal vs diseño corto en chat. |
| [`writing-plans`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/docs/superpowers-main/skills/writing-plans/SKILL.md) | Crea planes de implementación atómicos, sin *placeholders*, con interfaces y pasos de verificación explícitos. | **Sí** | Mejora directamente la calidad y rigor de los archivos `ai/shared/handoffs/<slug>.plan.md` generados por `fw-planner`. |
| [`executing-plans`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/docs/superpowers-main/skills/executing-plans/SKILL.md) | Ejecución interactiva por lotes de un plan dentro de la misma sesión con checkpoints humanos. | **No** | Nuestro pipeline es asíncrono y desacoplado por archivos de handoff entre herramientas (`ai/shared/PIPELINE.md`). |
| [`subagent-driven-development`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/docs/superpowers-main/skills/subagent-driven-development/SKILL.md) | Despacha implementador + revisor de spec + revisor de calidad por tarea con ledger y *breaker* de 5 rondas. | **Parcial** | La disciplina de revisión dual (spec + calidad) aplica a `fw-coder`/`fw-reviewer`, pero no los scripts bash locales. |
| [`test-driven-development`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/docs/superpowers-main/skills/test-driven-development/SKILL.md) | Ciclo Red-Green-Refactor estricto; prohíbe código de producción sin test fallando primero; mutation check. | **Parcial** | Aplica a lógica pura en headers (`src/*.h` con `test/` Unity); no aplica a registros de hardware AVR directo. |
| [`systematic-debugging`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/docs/superpowers-main/skills/systematic-debugging/SKILL.md) | Proceso de 4 fases para hallar causa raíz antes de proponer arreglos; trazado hacia atrás y defensa en profundidad. | **Sí** | Esencial para diagnosticar fallas de hardware/firmware, stalls y EEPROM en conjunto con `motor-startup-diagnostics`. |
| [`verification-before-completion`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/docs/superpowers-main/skills/verification-before-completion/SKILL.md) | Exige evidencia fresca de comandos de test/build antes de hacer afirmaciones de éxito o satisfacción. | **Sí** | Obliga a `fw-coder` y `fw-tester` a reportar logs reales de `pio run` y `pio test` sin asumir que compila. |
| [`requesting-code-review`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/docs/superpowers-main/skills/requesting-code-review/SKILL.md) | Estructura la solicitud de revisión con rangos de git, severidades (Critical/Important/Minor) y rúbrica. | **Sí** | Estandariza la entrega de `fw-coder` hacia `fw-reviewer` en `ai/shared/handoffs/<slug>.review.md`. |
| [`receiving-code-review`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/docs/superpowers-main/skills/receiving-code-review/SKILL.md) | Exige rigor técnico ante feedback; prohíbe respuestas complacientes ("¡Tenés razón!") y verifica contra el código. | **Sí** | Evita que `fw-coder` acepte ciegamente sugerencias que violen límites de 2KB SRAM o Safe States. |
| [`dispatching-parallel-agents`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/docs/superpowers-main/skills/dispatching-parallel-agents/SKILL.md) | Despacha subagentes concurrentes para investigar fallos independientes en paralelo. | **No** | Incompatible con opencode (bloqueo en SQLite/shadow-git) y con el acoplamiento global del ATmega328P. |
| [`using-git-worktrees`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/docs/superpowers-main/skills/using-git-worktrees/SKILL.md) | Crea y gestiona árboles de trabajo aislados en ramas de git secundarias. | **No** | Choca con el shadow-git de opencode; nuestro pipeline ya opera sobre ramas dedicadas en un único checkout. |
| [`finishing-a-development-branch`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/docs/superpowers-main/skills/finishing-a-development-branch/SKILL.md) | Menú interactivo de opciones (Merge local / PR / Conservar) tras verificar la suite de tests. | **Parcial** | La verificación de tests sirve, pero la decisión de merge a `main` en este proyecto es exclusiva de Claude o del usuario. |
| [`writing-skills`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/docs/superpowers-main/skills/writing-skills/SKILL.md) | TDD aplicado a la redacción de skills; reglas SDO (descripción = cuándo usar, no qué hace); blindaje contra excusas. | **Sí** | Guía de referencia para auditar y expandir nuestras skills en `.claude/skills/`. |

---

## C. ADOPTAR YA

Patrones y disciplinas de Superpowers que deben incorporarse inmediatamente a ACEL_HYUN_V3 para robustecer el trabajo de los agentes sin romper el flujo actual.

### 1. `verification-before-completion` (Verificación estricta con evidencia fresca)
- **Archivo fuente:** [`docs/superpowers-main/skills/verification-before-completion/SKILL.md`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/docs/superpowers-main/skills/verification-before-completion/SKILL.md)
- **Adaptación a AVR / PlatformIO:** 
  - Incorporar la ley de hierro: *Prohibido afirmar éxito, compilación limpia o tests verdes sin ejecutar y pegar la salida completa del comando*.
  - Comandos obligatorios en ACEL_HYUN_V3:
    1. `pio run -e nanoatmega328`: Debe reportar `SUCCESS`, cero warnings (`-Werror`) y el desglose de memoria: RAM% (límite 2048 B) y Flash% (límite 30720 B).
    2. `pio test -e native`: Debe reportar `PASSED` con el conteo exacto de pruebas (N/N tests).
- **Dónde vive:** En la skill compartida [`.claude/skills/pio-workflow/SKILL.md`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/.claude/skills/pio-workflow/SKILL.md), en [`AGENTS.md`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/AGENTS.md) §3 y en el prompt de [`.opencode/agent/fw-coder.md`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/.opencode/agent/fw-coder.md).
- **Esfuerzo:** **Bajo**.

### 2. `systematic-debugging` + `defense-in-depth` + `root-cause-tracing`
- **Archivos fuente:** 
  - [`docs/superpowers-main/skills/systematic-debugging/SKILL.md`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/docs/superpowers-main/skills/systematic-debugging/SKILL.md)
  - [`docs/superpowers-main/skills/systematic-debugging/defense-in-depth.md`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/docs/superpowers-main/skills/systematic-debugging/defense-in-depth.md)
  - [`docs/superpowers-main/skills/systematic-debugging/root-cause-tracing.md`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/docs/superpowers-main/skills/systematic-debugging/root-cause-tracing.md)
- **Adaptación a firmware embebido:**
  - Prohibir parches de síntomas (ej: agrandar dead-time a ciegas o desactivar un assert).
  - Adoptar el modelo de **4 capas de defensa** para seguridad de maquinaria:
    1. *Layer 1 (Validación de entrada):* Rango ADC y `checkSignalLoss()` en potenciómetros.
    2. *Layer 2 (Lógica de control):* Filtro EMA, límites software `cfg.mMin`/`cfg.mMax` y dead-time en PID.
    3. *Layer 3 (Guardas de hardware/Safe State):* Umbral de sobrecorriente `overcurrent.h` y watchdog `wdt_enable(WDTO_2S)`.
    4. *Layer 4 (Diagnóstico/Forensia):* Reporte EEPROM y telemetría de fallas en arranque.
  - Regla de 3 intentos: Si tras 3 intentos un fix no resuelve una falla en banco/tests, detenerse y cuestionar la arquitectura o el modelo de hardware en [`ai/hardware_target.json`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/ai/hardware_target.json).
- **Dónde vive:** Fusionar en [`.claude/skills/motor-startup-diagnostics/SKILL.md`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/.claude/skills/motor-startup-diagnostics/SKILL.md) y [`.claude/skills/embedded-safety-rules/SKILL.md`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/.claude/skills/embedded-safety-rules/SKILL.md).
- **Esfuerzo:** **Bajo**.

### 3. `receiving-code-review` (Anti-complacencia y rigor técnico)
- **Archivo fuente:** [`docs/superpowers-main/skills/receiving-code-review/SKILL.md`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/docs/superpowers-main/skills/receiving-code-review/SKILL.md)
- **Adaptación a ACEL_HYUN_V3:**
  - Prohibir a `fw-coder` frases de sumisión o complacencia ("Tenés razón", "Excelente punto", "Disculpas").
  - Obligar a `fw-coder` a verificar cada observación de `fw-reviewer` o Claude contra las invariantes de hardware:
    - ¿La sugerencia introduce asignación dinámica de memoria?
    - ¿Modifica los offsets de EEPROM violando `static_assert(sizeof(Config) <= EE_NOMINAL_ADDR)`?
    - ¿Altera la frecuencia de PWM superando los 25 kHz del BTS7960?
    - Si la sugerencia rompe un invariante, `fw-coder` debe presentar objeción técnica fundada citando [`ai/hardware_target.json`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/ai/hardware_target.json).
- **Dónde vive:** En [`.opencode/agent/fw-coder.md`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/.opencode/agent/fw-coder.md) y regla general en [`AGENTS.md`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/AGENTS.md).
- **Esfuerzo:** **Bajo**.

### 4. Estructura de `writing-plans` (Planes sin ambigüedades ni *placeholders*)
- **Archivo fuente:** [`docs/superpowers-main/skills/writing-plans/SKILL.md`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/docs/superpowers-main/skills/writing-plans/SKILL.md)
- **Adaptación al handoff de `fw-planner`:**
  - Estandarizar la sección de cada tarea en `ai/shared/handoffs/<slug>.plan.md` con:
    - **Archivos:** Exactos con rangos de líneas.
    - **Interfaces:** Bloques `Consumes:` y `Produces:` con firmas de función de tipos fijos `<cstdint>` explícitas.
    - **Safe-States:** Qué estado toma el puente H ante fallo a mitad de ejecución.
    - **Prohibición de *placeholders*:** Cero "TODO", "TBD", "agregar validación apropiada". Todo código y caso de test debe estar completamente escrito.
- **Dónde vive:** En [`.claude/agents/fw-planner.md`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/.claude/agents/fw-planner.md) y [`.agents/agents/fw-planner/agent.md`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/.agents/agents/fw-planner/agent.md).
- **Esfuerzo:** **Bajo**.

### 5. Skill Discovery Optimization (SDO) de `writing-skills`
- **Archivo fuente:** [`docs/superpowers-main/skills/writing-skills/SKILL.md`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/docs/superpowers-main/skills/writing-skills/SKILL.md) (Sección *SDO*)
- **Adaptación a nuestras skills:**
  - Regla: La `description` en YAML debe redactarse en tercera persona y definir **estrictamente cuándo usar la skill** (síntomas, disparadores), **nunca resumir el procedimiento**. Resumir el procedimiento causa que los modelos sigan el resumen del frontmatter en lugar de leer el cuerpo completo de la skill.
  - Auditar las 5 skills en `.claude/skills/` bajo esta regla.
- **Dónde vive:** En los archivos `SKILL.md` de `.claude/skills/`.
- **Esfuerzo:** **Bajo**.

---

## D. ADAPTAR CON CAMBIOS

Metodologías valiosas de Superpowers que requieren adaptación específica para encajar con el pipeline existente y las restricciones de hardware.

### 1. `brainstorming` (Clasificación de tareas Spike / Bounded / Architectural)
- **Archivo fuente:** [`docs/superpowers-main/skills/brainstorming/SKILL.md`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/docs/superpowers-main/skills/brainstorming/SKILL.md)
- **Qué se toma:**
  - La clasificación previa antes de tocar código:
    - **Spike:** Pregunta de factibilidad o prueba rápida descartable.
    - **Bounded:** Cambio acotado sobre código existente (un fix en un archivo, ajuste de constante). Se discute el diseño corto en chat y se implementa directo tras aprobación, sin plan pesado.
    - **Architectural:** Cambios que tocan máquinas de estado, etapas de potencia, pines o Safe State. Dispara el pipeline completo: `fw-planner` -> `ai/shared/handoffs/<slug>.plan.md`.
  - El *Hard Gate*: Prohibido escribir código sin la confirmación explícita del usuario o de Claude.
- **Qué se descarta:**
  - El *Visual Companion* (servidor Node/Express en navegador para maquetas web): totalmente irrelevante para firmware de microcontrolador.
  - La ruta de guardado en `docs/superpowers/specs/`: mantenemos [`ai/shared/handoffs/`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/ai/shared/PIPELINE.md).

### 2. `test-driven-development` (TDD para Firmware MISRA C++)
- **Archivos fuente:** 
  - [`docs/superpowers-main/skills/test-driven-development/SKILL.md`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/docs/superpowers-main/skills/test-driven-development/SKILL.md)
  - [`docs/superpowers-main/skills/test-driven-development/writing-good-tests.md`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/docs/superpowers-main/skills/test-driven-development/writing-good-tests.md)
- **Qué se toma:**
  - El ciclo Red-Green-Refactor estricto para **toda la lógica pura en headers** (`src/signal_loss.h`, `src/endpoint_current.h`, `src/overcurrent.h`, `src/pid_filter.h`).
  - La regla de **Mutation Check**: Cada test debe fallar si se altera un operador, constante o condición de Safe State.
  - Prohibición de *change detectors* y pruebas tautológicas que prueban el mock en vez de la lógica.
- **Qué se descarta:**
  - La aplicación dogmática de TDD a registros directos de hardware AVR (`TCCR1A`, `OCR1A`, inicialización de pines). En un microcontrolador de 8 bits sin sistema operativo, la configuración de periféricos de bajo nivel se verifica mediante compilación estricta AVR (`pio run -e nanoatmega328`), revisión estática de código y validación en banco de pruebas físico.

### 3. `subagent-driven-development` (Bucle de revisión con límite de rondas)
- **Archivo fuente:** [`docs/superpowers-main/skills/subagent-driven-development/SKILL.md`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/docs/superpowers-main/skills/subagent-driven-development/SKILL.md)
- **Qué se toma:**
  - La estructura de revisión dual: **Spec Compliance** (¿implementó exactamente lo acordado?) + **Quality Review** (MISRA C++, 0 Dynamic RAM, Safe State, PWM <= 25 kHz, Watchdog).
  - El **Circuit Breaker** (máximo 5 rondas de corrección): Si en 5 iteraciones `fw-coder` y `fw-reviewer` no convergen, se detiene el bucle y escala a Claude Code como árbitro final (`AGENTS.md` §4).
- **Qué se descarta:**
  - Los scripts bash internos de workspace (`scripts/sdd-workspace`, `scripts/task-brief`, `scripts/review-package`): asumen entornos Node/TS con herramientas bash integradas en una sola sesión interactiva. En nuestro caso, la coordinación es asíncrona mediante archivos en `ai/shared/handoffs/`.

---

## E. NO ADOPTAR

Componentes y prácticas de Superpowers que no aplican o resultan contraproducentes para ACEL_HYUN_V3.

1. **`using-git-worktrees` (Worktrees automáticos de git):**
   - *Motivo:* Tal como se documentó en [`ai/shared/LEARNINGS.md`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/ai/shared/LEARNINGS.md) (hallazgo 2026-08-28), `opencode` sufre contención de lock en su base SQLite global (`opencode.db`) y en su shadow-git de snapshots cuando se ejecutan múltiples árboles o instancias concurrentes. Nuestro flujo opera sobre ramas directas `feat/<slug>` en un único checkout limpio.
2. **`dispatching-parallel-agents` (Paralelismo concurrente de agentes):**
   - *Motivo:* Prohibido en [`ai/shared/PIPELINE.md`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/ai/shared/PIPELINE.md) §4. El firmware de un único microcontrolador ATmega328P posee recursos físicos compartidos (Timer1, ADC, 2KB SRAM) fuertemente acoplados; paralelizar implementaciones genera conflictos de estado y cuelgues de herramientas.
3. **Visual Companion (`skills/brainstorming/visual-companion.md`):**
   - *Motivo:* Diseñado para prototipar UIs web y wireframes en React/HTML. ACEL_HYUN_V3 es firmware embebido sin interfaz gráfica web.
4. **Auto-merge de `finishing-a-development-branch`:**
   - *Motivo:* En código de seguridad para maquinaria pesada, ningún agente realiza merge automático a `main`. El merge final es potestad exclusiva de Claude Code o del usuario humano ([`AGENTS.md`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/AGENTS.md) §4 y [`ai/shared/PIPELINE.md`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/ai/shared/PIPELINE.md) §2.7).

---

## F. Packaging multi-harness: Evaluación y recomendación

Superpowers resuelve el soporte multi-harness mediante cuatro mecanismos distintos según la plataforma ([`docs/superpowers-main/docs/porting-to-a-new-harness.md`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/docs/superpowers-main/docs/porting-to-a-new-harness.md)):
- **Shape A (Shell Hook):** Claude Code / Cursor vía `.claude-plugin/plugin.json` + `hooks/hooks.json` ejecutando un script wrapper (`run-hook.cmd` / `session-start`).
- **Shape B (In-Process Plugin JS/TS):** OpenCode (`.opencode/plugins/superpowers.js`) y Pi (`.pi/extensions/superpowers.ts`), mutando el array de mensajes en runtime y registrando paths vía API.
- **Shape C (Instructions File):** Gemini CLI (`gemini-extension.json` + `GEMINI.md` con `@`-includes).
- **Marketplaces / Plugins:** `.claude-plugin/marketplace.json`, `.agents/plugins/marketplace.json`.

### Comparación con el setup actual de ACEL_HYUN_V3

Actualmente, ACEL_HYUN_V3 utiliza un enfoque **declarativo nativo unificado**:
1. **Fuente de verdad única de skills:** Carpeta física [`.claude/skills/`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/.claude/skills/).
2. **Proyección en OpenCode:** En [`opencode.jsonc`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/opencode.jsonc):
   ```jsonc
   "skills": {
     "paths": [".claude/skills"]
   }
   ```
3. **Proyección en Antigravity / agy:** En [`.agents/skills.json`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/.agents/skills.json):
   ```json
   {
     "entries": [
       { "path": ".claude/skills" }
     ]
   }
   ```
4. **Proyección en Claude Code:** Auto-descubrimiento nativo de `.claude/skills/`.

### Recomendación concreta
**Mantener nuestro esquema declarativo actual y NO adoptar plugins ejecutables JS ni hooks complejos.**
- *Por qué:* El esquema actual de ACEL_HYUN_V3 no requiere runtime de Node.js/Bun en ejecución headless, no tiene dependencias de compilación ni riesgo de colapso por scripts de hooks en entornos no interactivos. Cada harness (Claude, OpenCode, agy) lee directamente los archivos markdown de `.claude/skills/` de forma nativa.
- *Qué sí tomamos:* La estructura interna de los archivos `SKILL.md` (frontmatter YAML con triggers puros, secciones de Red Flags y tablas de anti-racionalización).

---

## G. Plan de adopción priorizado por ratio impacto / esfuerzo

Lista ordenada de acciones concretas a implementar:

1. **[Impacto: Muy Alto / Esfuerzo: Mínimo] Exigir evidencia fresca de compilación y tests (`verification-before-completion`):**
   - Actualizar [`.claude/skills/pio-workflow/SKILL.md`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/.claude/skills/pio-workflow/SKILL.md) y [`.opencode/agent/fw-coder.md`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/.opencode/agent/fw-coder.md) para prohibir el reporte de tarea completada sin adjuntar la salida íntegra de `pio run -e nanoatmega328` (con RAM% y Flash%) y `pio test -e native` (N/N verdes).

2. **[Impacto: Alto / Esfuerzo: Mínimo] Incorporar protocolo anti-complacencia en revisiones (`receiving-code-review`):**
   - Agregar en [`AGENTS.md`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/AGENTS.md) y [`.opencode/agent/fw-coder.md`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/.opencode/agent/fw-coder.md) la prohibición de respuestas de cortesía vacías y la obligación de auditar técnicamente las observaciones de revisión contra [`ai/hardware_target.json`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/ai/hardware_target.json) antes de implementar cambios.

3. **[Impacto: Alto / Esfuerzo: Bajo] Blindar la estructura de handoffs contra *placeholders* (`writing-plans`):**
   - Actualizar [`.claude/agents/fw-planner.md`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/.claude/agents/fw-planner.md) y [`.agents/agents/fw-planner/agent.md`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/.agents/agents/fw-planner/agent.md) para que los planes en `ai/shared/handoffs/<slug>.plan.md` incluyan bloques `Consumes`/`Produces` con tipos fijos `<cstdint>`, código completo sin "TODOs" y Safe-States explícitos.

4. **[Impacto: Alto / Esfuerzo: Bajo] Formalizar la depuración en 4 capas y causa raíz (`systematic-debugging`):**
   - Enriquecer [`.claude/skills/motor-startup-diagnostics/SKILL.md`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/.claude/skills/motor-startup-diagnostics/SKILL.md) con el patrón de 4 capas (entrada, control, guardas Safe State, telemetría) y la regla de límite de 3 intentos antes de cuestionar el modelo de hardware.

5. **[Impacto: Medio / Esfuerzo: Bajo] Optimizar frontmatters de skills existentes (SDO de `writing-skills`):**
   - Auditar las 5 skills de [`.claude/skills/`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/.claude/skills/) asegurando que los campos `description` contengan únicamente condiciones de activación ("Use when...") en 3ra persona, eliminando cualquier resumen procedimental.

6. **[Impacto: Medio / Esfuerzo: Bajo] Clasificación Spike / Bounded / Architectural (`brainstorming`):**
   - Documentar en [`AGENTS.md`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/AGENTS.md) y [`ai/shared/PIPELINE.md`](file:///home/seba/Documentos/proyectos-personales/ACEL_HYUN_V3/ACEL_HYUN_V3/ai/shared/PIPELINE.md) la vía Bounded (discusión corta en chat para cambios triviales de 1 archivo) para no sobrecargar el pipeline formal cuando no hay impacto de arquitectura.
