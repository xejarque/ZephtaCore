# Plan de validación de releases de ZephtaCore

Propuesta escrita sobre 1.19.1-ztc.1. No cambia las condiciones de publicación; lo ya ejecutado está en
[RELEASE_TEST_STATUS.md](RELEASE_TEST_STATUS.md). Los casos son objetivos de cobertura, incluidos los que ya existen y
conviene conservar. Las referencias R1–R12 son las de [MESHBENCH_ROADMAP.md](MESHBENCH_ROADMAP.md).

## 1. Matriz funcional por release

Para cada fila comprobar resultado en aplicación, estado persistido cuando proceda y tráfico esperado y prohibido. Usar ambos sentidos, candidato como origen, repetidor y destino cuando el rol lo permita. Mantener un control positivo oficial y otro con enlace cortado. Probar versión oficial fijada y anterior soportada, estable previa y candidato. Para funciones no soportadas verificar rechazo o descarte seguro.

| Área | Escenarios | Criterio observable |
|---|---|---|
| MeshCore identidad | Primer arranque, reinicio, restauración, nombres iguales, prefijos coincidentes, cambio de clave, anuncio firmado válido, alterado, antiguo y duplicado | Identidad estable, contacto correcto, sin suplantación ni repetición indebida |
| MeshCore rutas | Directo, flood, retorno aprendido, ruta caducada, hashes y longitudes admitidas, límite de saltos y un salto extra, ciclos, cadena mixta, diamante, partición y reunión | Ruta y saltos exactos, entrega única, sin bucles, recuperación por ruta alternativa |
| MeshCore políticas | Repeat on/off, wildcard, regiones anidadas, scope permitido y denegado, cambio en caliente y tras reinicio | Solo reenvíos autorizados, comprobar también ausencia en el receptor |
| MeshCore mensajes | DM, canal público y privado, texto vacío, UTF-8, máximo y máximo+1, ráfagas bidireccionales, ACK perdido, tardío, duplicado o ajeno, destino ausente | Contenido literal, ACK ligado al envío, error explícito y cola liberada |
| MeshCore gestión | Login correcto e incorrecto, permisos, sesión expirada, status, telemetría, CLI remota, reloj atrasado, repetición de petición, reinicio | Solo operaciones autorizadas, reloj monotónico y respuesta del nodo correcto |
| Companion | USB y BLE, conexión simultánea si se admite, desconexión a mitad de trama, fragmentación, concatenación, resincronización, contactos paginados, importación, borrado, cola offline llena | Compatibilidad con cliente oficial, orden y política de descarte verificables, sin pérdida silenciosa |
| Meshtastic referencia | Primero demostrar arranque, radio y API de un nodo oficial en simulación. Usar banco físico si falla. Oficial ↔ oficial, oficial ↔ candidato, dos oficiales separados por candidato | Verificar texto y metadatos decodificados por cliente independiente. NodeInfo por sí solo no prueba interoperabilidad |
| Meshtastic formato | Cabecera y flags, protobuf con campos desconocidos, truncados, orden variable, límites, puertos soportados y desconocidos, vectores oficiales en ambos sentidos | Bytes compatibles y rechazo sin mutar estado en datos inválidos |
| Meshtastic canales | Primario y secundarios, índices diferentes, nombre, PSK por defecto, AES-128/256, hash coincidente con otra clave, rotación y reinicio | El destinatario correcto descifra, sin entrega cruzada ni exposición de claves |
| Meshtastic privados | DM PKI, clave conocida, ausente, cambiada o incorrecta, mensaje alterado, ID repetido, ACK/NAK y timeout | Autenticación según modo, sin degradación inesperada ni ACK falso |
| Meshtastic enrutado | Hop start/limit 0, 1 y máximo, relay y next hop, rebroadcast según rol, SNR, cancelación por duplicado, mismo ID de distintos orígenes, ACK implícito y explícito | Cabecera y número de TX correctos, deduplicación por origen, sin tormentas |
| Meshtastic datos | NodeInfo, posición y privacidad, telemetría, batería, hora, precisión, traceroute y solicitudes de respuesta según soporte, base de nodos llena | Unidades y cadencia correctas, sin coordenadas cuando están desactivadas, expulsión predecible |
| Doble protocolo | Alternar y solapar DM, advert, NodeInfo y ACK, saturar un protocolo mientras el otro transmite, IDs y nombres coincidentes, cambiar preset o desactivar uno | Sin confusión de contactos, secretos, ACK o tramas. Medir equidad y latencia por protocolo |
| BBS y Lite | Ciclo de vida, privado/público, sincronización 2–4 nodos, revocación, conflicto, ventana 31/32/33, rotación, partición, reset y reingreso, almacenamiento lleno, reparación | Convergencia por ID y contenido, sin resucitar borrados ni filtrar privados |
| Radio | Perfiles compatibles e incompatibles, frecuencia, SF, BW, CR, CRC, CAD ocupado, pérdidas asimétricas, colisión parcial y total, captura, half-duplex, duty cycle, RX tras sueño | Correlacionar solapamiento real y resultado de cada TX. Dos emisiones por sí solas no prueban colisión |
| Recursos | Contactos, vecinos, colas, deduplicación y buffers en N−1/N/N+1, agotamiento y drenaje, wrap de ticks y de IDs, arranque sin hora ni GPS | Límites respetados, servicio recuperado, sin bloqueo ni crecimiento residual |
| Persistencia | Instalación limpia, migración desde estable y versión más antigua soportada, prefs legacy y JSON, archivo parcial, flash llena, pérdida de energía durante escritura | Preservar identidad, preferencias, canales, contactos y BBS según contrato, recuperación verificable |
| Actualización | Imagen válida, truncada, corrupta, incompatible y sin espacio, cortes por etapa, segundo arranque, USB/UF2, BLE DFU y WiFi OTA donde proceda | Imagen esperada arrancable, particiones ajenas intactas, recuperación según bootloader, sin asumir rollback |
| Hardware | RAK4631, Heltec V4.3, ProMicro y T1000-E según capacidades, variantes de radio, consola, GPS, pantalla, botón, sensores, batería, PA y sueño | Medir RF, consumo, despertar y estabilidad reales. Registrar placa, revisión e instrumento |

## 2. Ejecución y promoción

1. PR en Ubuntu. Host con sanitizadores, vectores de ambos protocolos, pruebas de límites, parsers con entradas generadas y semillas guardadas, validación de manifiesto. Tras R3 añadir smoke por rutas afectadas, informativo. macOS solo local.
2. Nocturna. Matriz completa de simulación, perfiles de pérdida repetibles y comparación con controles. R8 con native_sim y radio virtual para 20+ nodos, topologías densas y móviles. Comparar primero una cadena pequeña con Renode.
3. R9. Reproducir el salto de RTC1 alrededor de 512 s y probar varios wraps antes de confiar en Renode durante horas. Mientras tanto ejecutar 8/24/72 h continuas en banco o simulador validado. Medir deriva, memoria, colas, reinicios, escrituras y entregas por hora. Reiniciar entre tandas no equivale a un soak.
4. Candidato de release y cada sync. Compilar todas las filas publicables del manifiesto. Probar los binarios exactos que se distribuirán, guardar hashes, JUnit y trazas junto a la release, ejecutar migración y HIL representativo por familia y rol. Reservar pruebas destructivas a placas de laboratorio.
5. R4/R5. Mantener carácter informativo hasta decisión explícita. Proponer como obligatorios primero host y casos deterministas estables. Exigir cero entregas privadas indebidas, corrupción, reinicios inesperados y omisiones de casos obligatorios. Fijar presupuestos de rendimiento por perfil tras medir la estable. Un control roto invalida la comparación. Registrar excepciones con responsable y fecha de revisión.
