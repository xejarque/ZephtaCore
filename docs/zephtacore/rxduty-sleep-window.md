# Por qué `rxduty` en SX126x no duerme un 78 %

Investigación del 2026-11-24 para ahorrar batería en nodos solares con BW 62,5 kHz y SF7/SF8. Conclusión: la
aritmética de la ventana no es un defecto, y no se cambió.

## Lo que la limita

- **Completar la trama.** SX1261/2 DS Rev 2.2 §13.1.7: al detectar preámbulo el temporizador se reinicia con
  `2 × rxPeriod + sleepPeriod`, y con preámbulo largo debe cumplirse `Tpreamble + Theader <= 2 × rxPeriod + sleepPeriod`.
  La fórmula del proyecto reserva 14 símbolos donde el formato pide 12,25.
- **Detectar el preámbulo.** Lo que de verdad limita el sueño es esta regla: reservamos `P − 2D − 1` símbolos, la misma
  postura que RadioLib.

El perfil que duerme un 78 % (`P − 3,75` símbolos) cumple la primera regla sin ningún margen y relaja la segunda a
aproximadamente la mitad de la de RadioLib. Es otra postura de riesgo, no una corrección.

Quedaría un margen menor, de un 44 % a un 50–55 % de sueño, recortando `D` y el 5 % de reducción, pagado en tiempo sin
escuchar. Se decidió no hacerlo sin pedirlo expresamente y sin medir en placa.

## Qué quedó en el código

La aritmética está en `zc_lora_rx_duty_window()` y la fijan los tests de `tests/unit/ztc_lora_timing_tests.cpp`. Las
cifras de esta nota son de SX126x; el ciclo dual de LR11xx se describe en [LR_DUAL_RX.md](LR_DUAL_RX.md).
