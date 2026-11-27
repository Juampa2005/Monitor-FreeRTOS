
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "pico/stdlib.h"
#include "pico/stdio_usb.h"
#include "hardware/gpio.h"

#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"

/* ---------- Opciones para las pruebas del Mutex ---------- */
#ifndef USAR_MUTEX
#define USAR_MUTEX          1   /* 1: serial protegido   0: sin proteccion */
#endif
#ifndef PRUEBA_FRAGMENTOS
#define PRUEBA_FRAGMENTOS   0   /* 1: envia cada mensaje en pedazos (solo pruebas) */
#endif

/* ---------- Conexiones ---------- */
#define PIN_LED_ACTIVIDAD   PICO_DEFAULT_LED_PIN   /* LED integrado, GP25 */
#define PIN_LED_EVENTO      15                     /* LED externo + 330 ohm a GND */
#define PIN_BOTON           14                     /* boton entre GP14 y GND */

/* ---------- Prioridades y periodos ---------- */
#define PRIO_INDICADOR      1
#define PRIO_MONITOREO      2
#define PRIO_EVENTOS        3
#define PRIO_DIAGNOSTICO    1

#define PERIODO_INDICADOR_MS     500
#define PERIODO_MONITOREO_MS    1000
#define PERIODO_DIAGNOSTICO_MS  2000
#define ANTIRREBOTE_MS            30
#define ATENCION_LED_MS          500

#define PILA_TAREA           512   /* en palabras de 32 bits */

typedef struct {
    uint32_t velocidad_kmh;
    uint32_t rpm;
    uint32_t temperatura_c;
    uint32_t bateria_mv;
} DatosVehiculo;

static DatosVehiculo datos;                 /* compartido entre Task 2 y Task 4 */
static volatile uint32_t eventos_atendidos;
static volatile uint32_t instante_isr_us;

static SemaphoreHandle_t mutex_serial;
static SemaphoreHandle_t sem_boton;
static TaskHandle_t h_indicador, h_monitoreo, h_eventos, h_diagnostico;

/* ---------- Acceso al puerto serial USB CDC ---------- */
static void serial_tomar(void)
{
#if USAR_MUTEX
    xSemaphoreTake(mutex_serial, portMAX_DELAY);
#endif
}

static void serial_liberar(void)
{
#if USAR_MUTEX
    xSemaphoreGive(mutex_serial);
#endif
}

/* Envia texto ya formateado. Debe llamarse con el serial tomado. */
static void serial_enviar(const char *texto)
{
#if PRUEBA_FRAGMENTOS
    /* Cede la CPU entre pedazos para provocar la intercalacion de mensajes.
     * Solo para evidenciar el efecto del Mutex. */
    while (*texto != '\0') {
        for (int i = 0; i < 6 && *texto != '\0'; i++) {
            putchar(*texto++);
        }
        stdio_flush();
        vTaskDelay(pdMS_TO_TICKS(1));
    }
#else
    printf("%s", texto);
    stdio_flush();
#endif
}

/* Formatea FUERA de la seccion critica y solo protege el envio. */
static void registrar(const char *formato, ...)
{
    char mensaje[128];
    int n = snprintf(mensaje, sizeof mensaje, "[%8lu ms] ",
                     (unsigned long)(xTaskGetTickCount() * portTICK_PERIOD_MS));

    va_list args;
    va_start(args, formato);
    vsnprintf(mensaje + n, sizeof mensaje - (size_t)n, formato, args);
    va_end(args);

    serial_tomar();
    serial_enviar(mensaje);
    serial_enviar("\n");
    serial_liberar();
}

/* ---------- Task 1: Indicador ---------- */
static void tarea_indicador(void *param)
{
    (void)param;
    bool encendido = false;
    TickType_t ultimo = xTaskGetTickCount();

    for (;;) {
        encendido = !encendido;
        gpio_put(PIN_LED_ACTIVIDAD, encendido);
        registrar("[Task 1: Led %s]", encendido ? "on" : "off");
        vTaskDelayUntil(&ultimo, pdMS_TO_TICKS(PERIODO_INDICADOR_MS));
    }
}

/* ---------- Task 2: Monitoreo (sensores simulados) ---------- */
static void tarea_monitoreo(void *param)
{
    (void)param;
    uint32_t paso = 0;
    TickType_t ultimo = xTaskGetTickCount();

    for (;;) {
        DatosVehiculo nuevo = {
            .velocidad_kmh = 40 + (paso * 7) % 81,          /* 40..120 */
            .rpm           = 1500 + (paso * 230) % 2501,    /* 1500..4000 */
            .temperatura_c = 80 + paso % 21,                /* 80..100 */
            .bateria_mv    = 12200 + (paso * 90) % 1801     /* 12200..14000 */
        };

        /* Copia muy corta: seccion critica del kernel. */
        taskENTER_CRITICAL();
        datos = nuevo;
        taskEXIT_CRITICAL();

        registrar("[Task 2: Sensores actualizados #%lu]", (unsigned long)paso);
        paso++;
        vTaskDelayUntil(&ultimo, pdMS_TO_TICKS(PERIODO_MONITOREO_MS));
    }
}

/* ---------- ISR del boton ---------- */
static void isr_boton(uint gpio, uint32_t eventos)
{
    if (gpio == PIN_BOTON && (eventos & GPIO_IRQ_EDGE_FALL)) {
        BaseType_t despertar = pdFALSE;

        /* Se deshabilita hasta que la tarea termine el antirrebote. */
        gpio_set_irq_enabled(PIN_BOTON, GPIO_IRQ_EDGE_FALL, false);
        instante_isr_us = time_us_32();

        xSemaphoreGiveFromISR(sem_boton, &despertar);
        portYIELD_FROM_ISR(despertar);      /* cambia de inmediato a Task 3 */
    }
}

/* ---------- Task 3: Eventos ---------- */
static void tarea_eventos(void *param)
{
    (void)param;

    /* La interrupcion se habilita cuando el planificador ya esta activo. */
    gpio_set_irq_enabled_with_callback(PIN_BOTON, GPIO_IRQ_EDGE_FALL,
                                       true, &isr_boton);

    for (;;) {
        /* Bloqueada, sin consumir CPU, hasta que la ISR da el semaforo. */
        xSemaphoreTake(sem_boton, portMAX_DELAY);
        uint32_t latencia_us = time_us_32() - instante_isr_us;

        vTaskDelay(pdMS_TO_TICKS(ANTIRREBOTE_MS));
        if (!gpio_get(PIN_BOTON)) {         /* sigue presionado: evento valido */
            eventos_atendidos++;
            gpio_put(PIN_LED_EVENTO, 1);
            registrar("[Task 3: Evento #%lu atendido, latencia %lu us]",
                      (unsigned long)eventos_atendidos,
                      (unsigned long)latencia_us);
            vTaskDelay(pdMS_TO_TICKS(ATENCION_LED_MS));
            gpio_put(PIN_LED_EVENTO, 0);
        }

        /* Espera a que se suelte el boton y se estabilice. */
        do {
            while (!gpio_get(PIN_BOTON)) {
                vTaskDelay(pdMS_TO_TICKS(10));
            }
            vTaskDelay(pdMS_TO_TICKS(ANTIRREBOTE_MS));
        } while (!gpio_get(PIN_BOTON));

        gpio_set_irq_enabled(PIN_BOTON, GPIO_IRQ_EDGE_FALL, true);
    }
}

/* ---------- Task 4: Diagnostico ---------- */
static void tarea_diagnostico(void *param)
{
    (void)param;
    char linea[128];
    TickType_t ultimo = xTaskGetTickCount();

    for (;;) {
        DatosVehiculo copia;
        taskENTER_CRITICAL();
        copia = datos;
        taskEXIT_CRITICAL();

        unsigned long pila1 = (unsigned long)uxTaskGetStackHighWaterMark(h_indicador);
        unsigned long pila2 = (unsigned long)uxTaskGetStackHighWaterMark(h_monitoreo);
        unsigned long pila3 = (unsigned long)uxTaskGetStackHighWaterMark(h_eventos);
        unsigned long pila4 = (unsigned long)uxTaskGetStackHighWaterMark(h_diagnostico);

        /* Bloque de varias lineas: el Mutex evita que otra tarea lo parta. */
        serial_tomar();
        snprintf(linea, sizeof linea, "---- [%8lu ms] [Task 4: Diagnostico] ----\n",
                 (unsigned long)(xTaskGetTickCount() * portTICK_PERIOD_MS));
        serial_enviar(linea);
        snprintf(linea, sizeof linea, " vel=%lu km/h rpm=%lu temp=%lu C bat=%lu mV\n",
                 (unsigned long)copia.velocidad_kmh, (unsigned long)copia.rpm,
                 (unsigned long)copia.temperatura_c, (unsigned long)copia.bateria_mv);
        serial_enviar(linea);
        snprintf(linea, sizeof linea, " eventos=%lu heap libre=%lu bytes\n",
                 (unsigned long)eventos_atendidos,
                 (unsigned long)xPortGetFreeHeapSize());
        serial_enviar(linea);
        snprintf(linea, sizeof linea, " pila libre (palabras) T1=%lu T2=%lu T3=%lu T4=%lu\n",
                 pila1, pila2, pila3, pila4);
        serial_enviar(linea);
        serial_enviar("-------------------------------\n");
        serial_liberar();

        vTaskDelayUntil(&ultimo, pdMS_TO_TICKS(PERIODO_DIAGNOSTICO_MS));
    }
}

/* ---------- Ganchos de error ---------- */
void vApplicationStackOverflowHook(TaskHandle_t tarea, char *nombre)
{
    (void)tarea;
    panic("Desbordamiento de pila en %s", nombre);
}

void vApplicationMallocFailedHook(void)
{
    panic("Sin memoria en el heap de FreeRTOS");
}

static void configurar_pines(void)
{
    gpio_init(PIN_LED_ACTIVIDAD);
    gpio_set_dir(PIN_LED_ACTIVIDAD, GPIO_OUT);

    gpio_init(PIN_LED_EVENTO);
    gpio_set_dir(PIN_LED_EVENTO, GPIO_OUT);

    gpio_init(PIN_BOTON);
    gpio_set_dir(PIN_BOTON, GPIO_IN);
    gpio_pull_up(PIN_BOTON);                /* reposo = 1, presionado = 0 */
}

int main(void)
{
    stdio_init_all();
    configurar_pines();

    /* Hasta 5 s para abrir el monitor serial (antes de iniciar el kernel). */
    for (int i = 0; i < 50 && !stdio_usb_connected(); i++) {
        sleep_ms(100);
    }

    mutex_serial = xSemaphoreCreateMutex();
    sem_boton = xSemaphoreCreateBinary();
    configASSERT(mutex_serial != NULL);
    configASSERT(sem_boton != NULL);

    BaseType_t ok = pdPASS;
    ok &= xTaskCreate(tarea_indicador, "Indicador", PILA_TAREA, NULL,
                      PRIO_INDICADOR, &h_indicador);
    ok &= xTaskCreate(tarea_monitoreo, "Monitoreo", PILA_TAREA, NULL,
                      PRIO_MONITOREO, &h_monitoreo);
    ok &= xTaskCreate(tarea_eventos, "Eventos", PILA_TAREA, NULL,
                      PRIO_EVENTOS, &h_eventos);
    ok &= xTaskCreate(tarea_diagnostico, "Diagnostico", PILA_TAREA, NULL,
                      PRIO_DIAGNOSTICO, &h_diagnostico);
    configASSERT(ok == pdPASS);

    printf("\nSistema iniciado. USAR_MUTEX=%d PRUEBA_FRAGMENTOS=%d\n",
           USAR_MUTEX, PRUEBA_FRAGMENTOS);

    vTaskStartScheduler();

    panic("El planificador no pudo iniciar");
}
