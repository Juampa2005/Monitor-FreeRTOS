# Monitor de Vehículo con FreeRTOS
### Scheduling, Mutex y Semáforos

**Autor:** Juan Pablo Ruiz Gil  
**Proyecto:** Elementos Programables  
**Plataforma:** Raspberry Pi Pico (RP2040)  
**SDK:** Raspberry Pi Pico SDK 2.3.1  
**Sistema operativo:** FreeRTOS

## 1. Descripción del proyecto

Este proyecto implementa un sistema de monitoreo y diagnóstico de un vehículo utilizando una Raspberry Pi Pico y FreeRTOS.

El objetivo es demostrar el funcionamiento de la planificación de tareas (*Scheduling*), la sincronización mediante mutex, la comunicación mediante semáforos binarios y el manejo de interrupciones (ISR).

El sistema simula variables de un vehículo, detecta eventos mediante un botón físico y presenta información de diagnóstico a través del monitor serial USB.

## 2. Objetivos

- Implementar múltiples tareas concurrentes utilizando FreeRTOS.
- Comprender la asignación de prioridades y la planificación del procesador.
- Utilizar mutex para proteger el acceso compartido al puerto serial.
- Implementar semáforos binarios para comunicar interrupciones a las tareas.
- Aplicar secciones críticas para proteger variables compartidas.
- Medir la latencia de atención de eventos.
- Supervisar el consumo de memoria y el estado de las pilas de las tareas.

## 3. Materiales

| Componente | Descripción |
|---|---|
| Raspberry Pi Pico | Microcontrolador RP2040 |
| LED externo | Indicador de eventos |
| Resistencia de 330 Ω | Protección del LED |
| Pulsador | Generación de eventos |
| Protoboard | Conexiones eléctricas |
| Cables Dupont | Conexiones |

## 4. Conexiones

| Componente | GPIO | Conexión |
|---|---|---|
| LED integrado | GP25 | Indicador de actividad |
| LED externo | GP15 | LED con resistencia de 330 Ω a GND |
| Botón | GP14 | Entre GPIO y GND |

El botón utiliza una resistencia interna *Pull-Up*, por lo que su estado normal es HIGH y al presionarlo cambia a LOW.

## 5. Arquitectura del sistema

El programa está dividido en cuatro tareas independientes administradas por el planificador de FreeRTOS.

### Task 1: Indicador
- Prioridad: 1.
- Periodo: 500 ms.
- Alterna el estado del LED integrado.
- Registra cada cambio en el monitor serial.

### Task 2: Monitoreo
- Prioridad: 2.
- Periodo: 1000 ms.
- Simula la adquisición de variables de un vehículo.
- Actualiza la estructura compart