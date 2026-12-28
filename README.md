# Реєстратор інцидентів: super loop, FreeRTOS, QP/C

Навчальний проєкт із системного програмування. Один продукт зроблено трьома способами й виміряно однаково. Плата: Nucleo-C031C6 у симуляторі Wokwi (форма B).

| Робота | Код | Тег | Звіт |
|---|---|---|---|
| ЛР3, super loop (база для порівняння) | `firmware/App/lab3` | `lab3` | [обмеження](docs/limitations.md), [сценарії](docs/baseline-lab4.md) |
| ЛР4, FreeRTOS | `firmware/App/lab4` | `lab4` | [PDF](docs/lab4-report.pdf), [текст](docs/lab4-report.md) |
| ЛР5, QP/C поверх FreeRTOS | `firmware/App/lab5` | `lab5` | [PDF](docs/lab5-report.pdf), [текст](docs/lab5-report.md) |

Усі три прошивки лежать в одному дереві. Спільний код: `firmware/App/common`.

## Запуск

1. На https://wokwi.com створити проєкт STM32 Nucleo-C031C6.
2. Замінити вміст `diagram.json` на файл із цього репозиторію.
3. F1 → `Upload Firmware and Start Simulation` → файл із `release/`.
4. Команди вводити в поле під симуляцією.

| Команда | Дія |
|---|---|
| `RUN S1 10`, `RUN S2 20`, `RUN S3 20` | сценарій і звіт після нього |
| `REPORT`, `TASKS`, `QSTAT` (ЛР5) | статистика, задачі, черги |
| `LOG` | журнал із NVRAM |
| `MODE CARGO`, `MODE SITE` | профіль |
| `FAULT ON/OFF`, `BUSFAULT ON/OFF`, `BURST`, `CRASH` (ЛР3, ЛР4) | відмови та навантаження |
| `TEST INVM`, `INVS`, `STARVE`, `QUEUE`, `COST`, `MASK` | досліди ЛР4 |
| `TEST INV`, `STARVE`, `QUEUE`, `QSTRICT`, `COST`; `BAD n` | досліди ЛР5 |
| `TRACE ARM`, потім `TRACE` | хронологія перемикань |

## Збірка

Потрібні Python 3 і arm-none-eabi-gcc 13.2 (у PATH або шлях до `bin` у змінній `ARM_GCC_BIN`).

```
python tools/build.py lab3 lab4 lab5
```

Результат: `firmware/build/<назва>/`. У Windows проєкт краще тримати в короткому шляху, наприклад `C:\labs`: інакше довгі назви файлів не вміщуються. Для справжньої плати додати `-D SIM_MASK=0`: у Wokwi порт FreeRTOS доповнено через помилки моделі ([деталі](docs/hardware-components.md)). На платі не перевірялося.

Варіанти для дослідів: `-D CFG_TICK=100U`, `-D CFG_HEAP=4200U`, `-D STK_LOGGER=50U` (ЛР4); `-D CFG_TICK=200U`, `-D STK_LOGGER=80U`, `-D BIG_POOL=1U` (ЛР5).

## Інструменти

`tools/analyze.py` розбирає логи, `tools/tables.py` складає порівняльні таблиці, `tools/sizes.py` рахує пам'ять за складовими, `tools/figures.py` малює діаграми, `tools/md2pdf.py` друкує PDF.

## Ліцензії

FreeRTOS-Kernel V11.1.0 (MIT), QP/C 8.1.6 (GPLv3), STM32C0 HAL (BSD-3-Clause), CMSIS (Apache-2.0). Через QP/C прошивка ЛР5 поширюється за GPLv3.
