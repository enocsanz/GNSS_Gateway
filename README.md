# GNSS Gateway v3

GNSS Gateway v3 es un firmware avanzado para un M5Stick-C Plus diseñado para operar como un puente y servidor NTRIP para receptores GNSS de alta precisión (como el SparkFun u-blox ZED-F9P). El gateway conecta tu receptor GNSS vía Bluetooth (o I2C / Serial1), recolecta los datos de posición y gestiona el flujo de correcciones RTCM (Networked Transport of RTCM via Internet Protocol) para obtener posicionamiento cinemático en tiempo real (RTK).

## Características Principales

- **Conectividad Múltiple:** Soporta la conexión al receptor GNSS mediante interfaz Bluetooth (SPP), I2C o Serial1.
- **NTRIP Caster Local:** Permite difundir correcciones locales RTCM a hasta 4 clientes conectados a la red del Gateway.
- **NTRIP Client Integrado:** Permite conectarse a estaciones base NTRIP externas a través de Internet (vía Wi-Fi) para inyectar correcciones RTK directamente al rover GNSS.
- **Configuración Vía Web:** Panel de control accesible mediante Wi-Fi local para modificar puertos, parámetros de NTRIP y el modo RTK de forma inalámbrica.
- **Auto-reconocimiento de Bluetooth:** El sistema guarda en memoria la información de dispositivos emparejados previamente, facilitando el reinicio del flujo de trabajo sin requerir reemparejamiento manual.

## Requisitos de Hardware

- **Microcontrolador:** M5Stick-C Plus (ESP32-PICO-D4).
- **Módulo GNSS:** SparkFun u-blox GNSS v3 (ZED-F9P o compatible) con soporte para RTK.
- **Antena:** Antena multibanda activa apropiada para la frecuencia del u-blox.

## Últimas Mejoras y Correcciones (v3)

Se introdujeron optimizaciones críticas sobre el flujo SPP (Serial Port Profile) del Bluetooth y la lectura de correcciones RTK:

- **Inicialización Condicionada del GNSS:** El firmware original intentaba leer u-blox solo si este se reconocía al inicio. Se aplicó una solución en `main.cpp` para forzar la re-inicialización y refresco automático de `webConfig.initGNSS()` tras conectarse y/o emparejarse con un receptor Bluetooth sobre la marcha. Esto remedia bloqueos temporales e ignora el silencioso `[BT] ⚠ Buffer overflow` que el SPP sufría cuando los datos llegaban antes de que el objeto GNSS los esperase.
- **Fragmentación Segura de RTCM (NTRIP Client):** Para evitar desbordamientos de datos (TX Buffer Overflow) que corrompían las comunicaciones RTCM asíncronas vía SPP, se rediseñó la carga útil de reenvío de NTRIP hacia el u-blox. Ahora las recolecciones de red fluyen pacíficamente hacia el GNSS enviando paquetes de `128` bytes (en vez de *512 bytes*), resolviendo por completo las desconexiones temporales y permitiendo a u-blox lograr el estatus **3D Fix (RTK Fixed)** de manera estable.

## Uso Básico

1. **Alimentación:** Enciende ambos dispositivos (M5Stick-C Plus y el receptor SparkFun u-blox).
2. **Emparejamiento / Descubrimiento:** La pantalla mostrará dispositivos Bluetooth escaneados. Usa los botones **A** y **B** para seleccionar el receptor y conectarte (se debe emparejar con un PIN predeterminado o existente en las memorias del receptor GNSS).
3. **Portal Cautivo / Dashboard:** Conéctate con un teléfono u ordenador a la red Wi-Fi `GNSS_GW` originada por el M5Stick-C Plus. Accede a `192.168.4.1` e ingresa la configuración deseada en la sección RTK Mode (*Rover*, *SurveyIn*, *Fixed* o *Disabled*).
4. **Visualización y Monitoreo:** Mantén presionado el botón central de ser necesario para reiniciar en el ciclo el descubrimiento. En modo operativo (RUNNING), el M5 mostrará en la interfaz los Bytes transmitidos en tiempo real u otra información de sincronía.
