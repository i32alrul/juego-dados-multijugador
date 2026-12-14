/***************************************************************************************
 * INCLUSIÓN DE LIBRERÍAS DEL SISTEMA
 * -------------------------------------------------------------------------------------
 * Se incluyen las cabeceras necesarias para el uso de sockets, entrada/salida estándar,
 * control de señales, gestión de errores, y utilidades generales del sistema.
 ***************************************************************************************/
#include <stdio.h>          // Entrada y salida estándar (printf, perror, etc.)
#include <sys/types.h>      // Definición de tipos de datos para sockets
#include <sys/socket.h>     // Funciones principales de sockets (socket, bind, listen, etc.)
#include <sys/select.h>     // Función select() para multiplexación de E/S
#include <netinet/in.h>     // Estructuras para direcciones de Internet (sockaddr_in)
#include <netdb.h>          // Manejo de direcciones y nombres de host
#include <stdlib.h>         // Funciones de utilidad general (malloc, exit, etc.)
#include <string.h>         // Manipulación de cadenas (strcmp, memset, etc.)
#include <signal.h>         // Manejo de señales (signal, SIGINT, etc.)
#include <unistd.h>         // Funciones del sistema POSIX (close, read, write, etc.)
#include <time.h>           // Control de tiempo y generación de aleatorios (srand, time)
#include <arpa/inet.h>      // Conversión entre direcciones IP y nombres
#include <errno.h>          // Gestión de códigos de error del sistema

/***************************************************************************************
 * DEFINICIÓN DE CONSTANTES GLOBALES
 * -------------------------------------------------------------------------------------
 * Estas constantes determinan los límites de funcionamiento del servidor, como el número
 * máximo de clientes, usuarios y partidas, además del tamaño de los mensajes y el nombre
 * del archivo donde se almacenan los usuarios registrados.
 ***************************************************************************************/
#define MSG_SIZE 200                        // Tamaño máximo de los mensajes enviados/recibidos
#define MAX_CLIENTS 20                      // Número máximo de clientes conectados simultáneamente
#define MAX_USUARIOS 100                    // Número máximo de usuarios registrados en el sistema
#define FICHERO_USUARIOS "usuarios.txt"     // Archivo donde se guardan los usuarios y contraseñas
#define MAX_PARTIDAS 10                     // Número máximo de partidas activas a la vez

/***************************************************************************************
 * VARIABLES GLOBALES DEL SERVIDOR
 ***************************************************************************************/

// Vector que indica si un usuario registrado está actualmente conectado.
// Valor 1 si el usuario ha iniciado sesión, 0 en caso contrario.
int usuarioConectado[MAX_USUARIOS] = {0};

/***************************************************************************************
 * ESTRUCTURA DE DATOS: Usuario
 * -------------------------------------------------------------------------------------
 * Almacena la información de los usuarios registrados, incluyendo su nombre y contraseña.
 ***************************************************************************************/
struct Usuario {
    char nombre[50];     // Nombre del usuario
    char password[50];   // Contraseña asociada
};

// Array que almacena todos los usuarios registrados en el sistema
struct Usuario usuarios[MAX_USUARIOS];
int numUsuarios = 0;     // Número actual de usuarios registrados

/***************************************************************************************
 * ESTRUCTURA DE DATOS: Partida
 * -------------------------------------------------------------------------------------
 * Representa una partida entre dos jugadores. Contiene la información necesaria para
 * gestionar el estado del juego, incluyendo nombres, puntuaciones y turnos.
 ***************************************************************************************/
struct Partida {
    int activa;                 // Indica si la partida está activa (1) o no (0)
    int jugador1;               // Descriptor de socket del jugador 1
    int jugador2;               // Descriptor de socket del jugador 2
    char nombreJugador1[50];    // Nombre del jugador 1
    char nombreJugador2[50];    // Nombre del jugador 2
    int numeroObjetivo;         // Número objetivo a alcanzar con los dados
    int puntuacion1;            // Puntuación acumulada del jugador 1
    int puntuacion2;            // Puntuación acumulada del jugador 2
    int turnosSinTirar1;        // Veces consecutivas que el jugador 1 no ha tirado
    int turnosSinTirar2;        // Veces consecutivas que el jugador 2 no ha tirado
    int dadoAnterior1;          // Último valor del dado lanzado por el jugador 1
    int dadoAnterior2;          // Último valor del dado lanzado por el jugador 2
    int turnoActual;            // Indica de quién es el turno (1 o 2)
    int plantado1;              // 1 si el jugador 1 se ha plantado
    int plantado2;              // 1 si el jugador 2 se ha plantado
    int igual1;                 // Jugador 1 ha alcanzado el valor objetivo exactamente
    int igual2;                 // Jugador 2 ha alcanzado el valor objetivo exactamente
    int perdedor1;              // Jugador 1 ha superado el valor objetivo
    int perdedor2;              // Jugador 2 ha superado el valor objetivo
};

// Array que almacena las partidas activas
struct Partida partidas[MAX_PARTIDAS];

// Variable que guarda el descriptor del jugador que está esperando oponente (-1 si no hay ninguno)
int jugadorEsperando = -1;

int perdedor=0;
int igual=0;


/***************************************************************************************
 * ARRAYS DE ESTADO POR DESCRIPTOR DE SOCKET
 * -------------------------------------------------------------------------------------
 * Estas estructuras permiten gestionar la información de los clientes conectados al
 * servidor, indexados por su descriptor de socket (fd).
 ***************************************************************************************/
static int clientesValidados[FD_SETSIZE];        // 1 si el cliente ha sido autenticado correctamente
static char nombreClientes[FD_SETSIZE][50];      // Nombre de usuario asociado a cada descriptor
static int pendingUsuarioIndex[FD_SETSIZE];      // Índice del usuario pendiente de introducir PASSWORD

/***************************************************************************************
 * VARIABLES AUXILIARES DE CONTROL DE CLIENTES
 ***************************************************************************************/
int arrayClientes[MAX_CLIENTS];   // Array que almacena los descriptores de clientes conectados
int numClientes = 0;              // Número actual de clientes conectados

/***************************************************************************************
 * DECLARACIÓN DE PROTOTIPOS DE FUNCIONES
 * -------------------------------------------------------------------------------------
 * Se declaran las funciones utilizadas a lo largo del programa, antes de su definición.
 ***************************************************************************************/
void manejador(int signum);                                    // Manejador de la señal SIGINT (Ctrl+C)
void salirCliente(int socket, fd_set * readfds);               // Desconecta limpiamente un cliente
void cargarUsuarios();                                         // Carga los usuarios desde el fichero
void guardarUsuario(const char *nombre, const char *password); // Guarda un nuevo usuario en el fichero
int buscarPartidaPorJugador(int socket);                       // Devuelve el índice de la partida del jugador
void procesarTirarDados(int socket, int numDados);             // Lógica del comando TIRAR-DADOS
void procesarNoTirar(int socket);                              // Lógica del comando NO-TIRAR-DADOS
void procesarPlantarme(int socket);                            // Lógica del comando PLANTARME

/***************************************************************************************
 * FUNCIÓN PRINCIPAL DEL SERVIDOR
 * -------------------------------------------------------------------------------------
 * Configura el socket servidor, lo pone en escucha y gestiona múltiples clientes mediante
 * el uso de la función select(). Permite recibir y procesar mensajes tanto de los clientes
 * como del propio administrador del servidor.
 ***************************************************************************************/
int main() {
    int sd, new_sd;                      // Descriptores de socket (servidor y nuevo cliente)
    struct sockaddr_in sockname, from;   // Estructuras para la dirección local y del cliente
    char buffer[MSG_SIZE+1];             // Búfer de recepción de mensajes
    socklen_t from_len;                  // Longitud de la dirección del cliente
    fd_set readfds, auxfds;              // Conjuntos de descriptores para select()
    int i, j;                            // Variables auxiliares
    int on = 1;                          // Opción para reutilizar dirección del socket

    srand(time(NULL));                   // Inicializa el generador de números aleatorios
    cargarUsuarios();                    // Carga los usuarios existentes desde el fichero

    /***********************************************************************************
     * CREACIÓN Y CONFIGURACIÓN DEL SOCKET SERVIDOR
     ***********************************************************************************/
    sd = socket(AF_INET, SOCK_STREAM, 0);        // Crea un socket TCP
    if (sd == -1) {
        perror("No se puede abrir el socket");
        exit(1);
    }

    // Permite reutilizar la dirección local tras reiniciar el servidor
    if (setsockopt(sd, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on)) < 0) {
        perror("setsockopt");
    }

    // Asigna los parámetros del socket (familia, puerto y dirección)
    sockname.sin_family = AF_INET;
    sockname.sin_port = htons(1865);             // Puerto del servidor (convertido a formato de red)
    sockname.sin_addr.s_addr = INADDR_ANY;       // Acepta conexiones desde cualquier interfaz

    // Enlaza el socket a la dirección especificada
    if (bind(sd, (struct sockaddr *)&sockname, sizeof(sockname)) == -1) {
        perror("Error en bind");
        close(sd);
        exit(1);
    }

    // Coloca el socket en modo escucha (máximo 10 conexiones pendientes)
    if (listen(sd, 10) == -1) {
        perror("listen");
        close(sd);
        exit(1);
    }

    printf("[INFO]: Servidor escuchando en puerto 1865\n");

    /***********************************************************************************
     * INICIALIZACIÓN DE CONJUNTOS DE DESCRIPTORES Y VARIABLES DE CONTROL
     ***********************************************************************************/
    FD_ZERO(&readfds);          // Inicializa el conjunto principal de descriptores
    FD_SET(sd, &readfds);       // Añade el socket del servidor (para aceptar conexiones)
    FD_SET(0, &readfds);        // Añade la entrada estándar (teclado) para comandos del admin

    signal(SIGINT, manejador);  // Asocia la señal SIGINT (Ctrl+C) al manejador correspondiente

    // Inicializa el estado de las partidas (todas inactivas)
    for (int p = 0; p < MAX_PARTIDAS; p++) {
        partidas[p].activa = 0;
    }

    // Inicializa los estados de los clientes
    for (i = 0; i < FD_SETSIZE; i++) {
        clientesValidados[i] = 0;
        nombreClientes[i][0] = '\0';
        pendingUsuarioIndex[i] = -1;
    }

    // Establece el tamaño inicial de la estructura de dirección del cliente
    from_len = sizeof(from);

    /***************************************************************************************
     * BUCLE PRINCIPAL DEL SERVIDOR
     * -------------------------------------------------------------------------------------
     * Este bucle se ejecuta indefinidamente mientras el servidor esté activo.
     * Se utiliza la función `select()` para la multiplexación de E/S, permitiendo al servidor
     * atender múltiples clientes de forma concurrente sin necesidad de usar hilos.
     ***************************************************************************************/
    while (1) {
        // Copiamos el conjunto principal de descriptores a uno auxiliar
        auxfds = readfds;

        // Calculamos el descriptor máximo (necesario para select)
        int maxfd = sd > 0 ? sd : 0;
        if (numClientes > 0) {
            for (j = 0; j < numClientes; j++) {
                if (arrayClientes[j] > maxfd) maxfd = arrayClientes[j];
            }
        }

        // Esperamos actividad en cualquiera de los descriptores (bloqueante)
        int ready = select(maxfd + 1, &auxfds, NULL, NULL, NULL);
        if (ready < 0) {
            if (errno == EINTR) continue;  // Reiniciar si select() fue interrumpido por una señal
            perror("select");
            break;
        }

        /***********************************************************************************
         * GESTIÓN DE NUEVAS CONEXIONES DE CLIENTES
         ***********************************************************************************/
        if (FD_ISSET(sd, &auxfds)) {
            new_sd = accept(sd, (struct sockaddr *)&from, &from_len);
            if (new_sd == -1) {
                perror("accept");
            } else {
                // Si el número de clientes no ha superado el máximo permitido
                if (numClientes < MAX_CLIENTS) {
                    // Añadimos el nuevo cliente al sistema
                    arrayClientes[numClientes++] = new_sd;
                    FD_SET(new_sd, &readfds);
                    clientesValidados[new_sd] = 0;
                    pendingUsuarioIndex[new_sd] = -1;

                    // Enviamos mensaje de bienvenida con instrucciones iniciales
                    char *bienv = "Bienvenido. Use REGISTRO -u usuario -p password o USUARIO <nombre>\n";
                    send(new_sd, bienv, strlen(bienv), 0);
                    printf("[INFO] Nuevo cliente conectado: fd=%d\n", new_sd);
                } else {
                    // Si se alcanza el límite máximo, rechazamos la conexión
                    char *msg = "Demasiados clientes conectados. Intenta más tarde.\n";
                    send(new_sd, msg, strlen(msg), 0);
                    close(new_sd);  // Cerramos solo este socket (no el servidor)
                    printf("[INFO] Cliente rechazado: límite de %d clientes alcanzado\n", MAX_CLIENTS);
                    continue;
                }
            }
        }

        /***********************************************************************************
         * ENTRADA DE COMANDOS DESDE EL TECLADO (STDIN)
         * ---------------------------------------------------------------------------------
         * Permite al administrador del servidor introducir comandos manualmente.
         * Por ejemplo, escribir "SALIR" para finalizar la ejecución del servidor.
         ***********************************************************************************/
        if (FD_ISSET(0, &auxfds)) {
            memset(buffer, 0, sizeof(buffer));
            if (fgets(buffer, sizeof(buffer), stdin) == NULL) continue;
            buffer[strcspn(buffer, "\n")] = '\0';  // Eliminamos salto de línea

            // Si el administrador escribe "SALIR", cerramos todas las conexiones activas
            if (strcmp(buffer, "SALIR") == 0) {
                for (j = 0; j < numClientes; j++) {
                    int fd = arrayClientes[j];
                    char *msg = "Desconexión servidor\n";
                    send(fd, msg, strlen(msg), 0);
                    close(fd);
                    FD_CLR(fd, &readfds);
                }
                close(sd);
                printf("[INFO] Servidor finalizado correctamente\n");
                exit(0);
            } else {
                // Otros comandos simplemente se imprimen en consola
                printf("[INFO] Comando servidor: %s\n", buffer);
            }
        }

        /***********************************************************************************
         * GESTIÓN DE MENSAJES RECIBIDOS DESDE LOS CLIENTES
         ***********************************************************************************/
        for (j = 0; j < numClientes; j++) {
            int fd = arrayClientes[j];
            if (FD_ISSET(fd, &auxfds)) {
                memset(buffer, 0, sizeof(buffer));
                int recibidos = recv(fd, buffer, MSG_SIZE, 0);

                // Si recv() devuelve <= 0, el cliente se ha desconectado
                if (recibidos <= 0) {
                    printf("[INFO] Cliente fd=%d desconectado\n", fd);
                    salirCliente(fd, &readfds);

                    // Eliminamos el cliente del array desplazando el resto
                    for (int k = j; k < numClientes - 1; k++){
                        arrayClientes[k] = arrayClientes[k + 1];
                    }
                    numClientes--;
                    j--; // Ajustamos el índice para revisar la nueva posición
                    continue;
                }

                buffer[strcspn(buffer, "\r\n")] = '\0'; // Limpiamos retorno de carro

                /***************************************************************************
                 * PROCESAMIENTO DE COMANDOS DE CLIENTE
                 * -------------------------------------------------------------------------
                 * A continuación, se identifican y procesan los distintos comandos que un
                 * cliente puede enviar al servidor.
                 ***************************************************************************/

                /*******************************
                 * REGISTRO DE NUEVO USUARIO
                 *******************************/
                if (strncmp(buffer, "REGISTRO -u ", 12) == 0) {
                    char nombre[50], password[50];
                    nombre[0] = '\0'; password[0] = '\0';

                    // Analizamos los parámetros del comando
                    if (sscanf(buffer, "REGISTRO -u %s -p %s", nombre, password) >= 2) {
                        int existe = 0;
                        // Comprobamos si el usuario ya está registrado
                        for (int u = 0; u < numUsuarios; u++) {
                            if (strcmp(usuarios[u].nombre, nombre) == 0) {
                                existe = 1;
                                break;
                            }
                        }

                        if (existe) {
                            char *msg = "-Err. Usuario ya existe\n";
                            send(fd, msg, strlen(msg), 0);
                        } else {
                            // Añadimos el nuevo usuario a la base de datos
                            strncpy(usuarios[numUsuarios].nombre, nombre, sizeof(usuarios[numUsuarios].nombre) - 1);
                            strncpy(usuarios[numUsuarios].password, password, sizeof(usuarios[numUsuarios].password) - 1);
                            numUsuarios++;
                            guardarUsuario(nombre, password);
                            char *msg = "+Ok. Usuario registrado\n";
                            send(fd, msg, strlen(msg), 0);
                        }
                    } else {
                        char *msg = "-Err. Formato REGISTRO invalido\n";
                        send(fd, msg, strlen(msg), 0);
                    }
                }

                /*******************************
                 * COMANDO USUARIO
                 *******************************/
                else if (strncmp(buffer, "USUARIO ", 8) == 0) {
                    char nombre[50]; nombre[0] = '\0';

                    // Extraemos el nombre de usuario
                    if (sscanf(buffer + 8, "%s", nombre) >= 1) {
                        int encontrado = -1;
                        // Buscamos el usuario en la base de datos
                        for (int u = 0; u < numUsuarios; u++) {
                            if (strcmp(usuarios[u].nombre, nombre) == 0) {
                                encontrado = u;
                                break;
                            }
                        }

                        if (encontrado >= 0) {
                            // Usuario encontrado → se espera su contraseña
                            pendingUsuarioIndex[fd] = encontrado;
                            strncpy(nombreClientes[fd], nombre, sizeof(nombreClientes[fd]) - 1);
                            char *msg = "+Ok. Usuario correcto\n";
                            send(fd, msg, strlen(msg), 0);
                        } else {
                            char *msg = "-Err. Usuario incorrecto\n";
                            send(fd, msg, strlen(msg), 0);
                        }
                    } else {
                        char *msg = "-Err. Formato USUARIO invalido\n";
                        send(fd, msg, strlen(msg), 0);
                    }
                }

                /*******************************
                 * COMANDO PASSWORD
                 *******************************/
                else if (strncmp(buffer, "PASSWORD ", 9) == 0) {
                    // Solo es válido si previamente se ha enviado "USUARIO"
                    if (pendingUsuarioIndex[fd] == -1) {
                        char *msg = "-Err. No se ha enviado USUARIO previamente\n";
                        send(fd, msg, strlen(msg), 0);
                    } else {
                        char pass[50]; pass[0] = '\0';
                        if (sscanf(buffer + 9, "%s", pass) >= 1) {
                            int idx = pendingUsuarioIndex[fd];

                            // Evita doble inicio de sesión con el mismo usuario
                            if (usuarioConectado[idx]) {
                                char *msg = "-Err. Usuario ya conectado\n";
                                send(fd, msg, strlen(msg), 0);
                                pendingUsuarioIndex[fd] = -1;
                                continue;
                            }

                            // Validamos la contraseña
                            if (strcmp(usuarios[idx].password, pass) == 0) {
                                clientesValidados[fd] = 1;
                                pendingUsuarioIndex[fd] = -1;
                                usuarioConectado[idx] = 1; // Marcamos al usuario como conectado
                                char *msg = "+Ok. Usuario validado\n";
                                send(fd, msg, strlen(msg), 0);
                                printf("[INFO] fd=%d autenticado como %s\n", fd, nombreClientes[fd]);
                            } else {
                                char *msg = "-Err. Error en la validación\n";
                                send(fd, msg, strlen(msg), 0);
                                pendingUsuarioIndex[fd] = -1;
                            }
                        } else {
                            char *msg = "-Err. Formato PASSWORD invalido\n";
                            send(fd, msg, strlen(msg), 0);
                        }
                    }
                }

                /*******************************
                 * COMANDO INICIAR-PARTIDA
                 *******************************/
                else if (strncmp(buffer, "INICIAR-PARTIDA", 15) == 0) {
                    if (!clientesValidados[fd]) {
                        char *msg = "-Err. Debes estar validado para iniciar una partida\n";
                        send(fd, msg, strlen(msg), 0);
                        continue;
                    }

                    // Si no hay nadie esperando, el cliente pasa a estar en espera
                    if (jugadorEsperando == -1) {
                        jugadorEsperando = fd;
                        char *msg = "+Ok. Esperando otro jugador...\n";
                        send(fd, msg, strlen(msg), 0);
                        printf("[INFO] fd=%d esperando partida\n", fd);
                    }
                    // Si el cliente ya estaba esperando
                    else if (jugadorEsperando == fd) {
                        char *msg = "-Err. Ya estás esperando otro jugador\n";
                        send(fd, msg, strlen(msg), 0);
                    }
                    // Si ya hay otro jugador esperando → se crea una nueva partida
                    else {
                        int indicePartida = -1;
                        for (int p = 0; p < MAX_PARTIDAS; p++)
                            if (!partidas[p].activa) { indicePartida = p; break; }

                        if (indicePartida == -1) {
                            char *msg = "-Err. No hay espacio para nuevas partidas\n";
                            send(fd, msg, strlen(msg), 0);
                            continue;
                        }

                        // Inicializamos la estructura de la partida
                        struct Partida *partida = &partidas[indicePartida];
                        partida->activa = 1;
                        partida->jugador1 = jugadorEsperando;
                        partida->jugador2 = fd;
                        partida->puntuacion1 = 0;
                        partida->puntuacion2 = 0;
                        partida->numeroObjetivo = (rand() % 141) + 60; // número aleatorio entre 60 y 200
                        partida->turnoActual = 1;
                        partida->plantado1 = partida->plantado2 = 0;
                        partida->igual1 = 0;
                        partida->igual2 = 0;
                        partida->perdedor1 = 0;
                        partida->perdedor2 = 0;

                        // Guardamos los nombres de ambos jugadores
                        strncpy(partida->nombreJugador1, nombreClientes[jugadorEsperando], sizeof(partida->nombreJugador1) - 1);
                        strncpy(partida->nombreJugador2, nombreClientes[fd], sizeof(partida->nombreJugador2) - 1);

                        // Notificamos el inicio de la partida a ambos jugadores
                        char msgbuf[200];
                        snprintf(msgbuf, sizeof(msgbuf), "+Ok. Empieza la partida. Número objetivo %d\n", partida->numeroObjetivo);
                        send(partida->jugador1, msgbuf, strlen(msgbuf), 0);
                        send(partida->jugador2, msgbuf, strlen(msgbuf), 0);

                        // Indicamos el turno inicial
                        send(partida->jugador1, "\n+Ok. Tu turno para jugar\n", strlen("+Ok. Tu turno para jugar\n"), 0);
                        send(partida->jugador2, "+Ok. Espera tu turno\n", strlen("+Ok. Espera tu turno\n"), 0);

                        printf("[INFO] Partida %d iniciada entre fd=%d(%s) y fd=%d(%s). Objetivo=%d\n",
                            indicePartida,
                            partida->jugador1, partida->nombreJugador1,
                            partida->jugador2, partida->nombreJugador2,
                            partida->numeroObjetivo);

                        jugadorEsperando = -1; // Liberamos el estado de espera
                    }
                }

                /*******************************
                 * OTROS COMANDOS DEL JUEGO
                 *******************************/
                else if (strncmp(buffer, "TIRAR-DADOS", 11) == 0) {
                    int numDados = 1;
                    if (sscanf(buffer, "TIRAR-DADOS %d", &numDados) == 1){
                        if(numDados==1 || numDados==2){
                            procesarTirarDados(fd, numDados);
                        }
                        else{
                            char msg[MSG_SIZE + 1];
                            snprintf(msg, sizeof(msg), "-Err. Formato TIRAR-DADOS inválido. Uso: TIRAR-DADOS [1|2]\n");
                            send(fd, msg, strlen(msg), 0);
                            continue;
                        }
                    }
                    else{
                        char msg[MSG_SIZE + 1];
                        snprintf(msg, sizeof(msg), "-Err. Formato TIRAR-DADOS inválido. Uso: TIRAR-DADOS [1|2]\n");
                        send(fd, msg, strlen(msg), 0);
                        continue;
                    }
                    
                }
                else if (strncmp(buffer, "NO-TIRAR-DADOS", 14) == 0) {
                    procesarNoTirar(fd);
                }
                else if (strncmp(buffer, "PLANTARME", 9) == 0) {
                    procesarPlantarme(fd);
                }

                /*******************************
                 * COMANDO SALIR
                 *******************************/
                else if (strncmp(buffer, "SALIR", 5) == 0) {
                    salirCliente(fd, &readfds);
                    for (int k = j; k < numClientes - 1; k++)
                        arrayClientes[k] = arrayClientes[k + 1];
                    numClientes--;
                    j--;
                    continue;
                }

                /*******************************
                 * COMANDO DESCONOCIDO
                 *******************************/
                else {
                    char msg[MSG_SIZE + 1];
                    snprintf(msg, sizeof(msg), "-Err. Comando no reconocido\n");
                    send(fd, msg, strlen(msg), 0);
                    printf("[INFO] Comando no reconocido desde fd=%d: %s\n", fd, buffer);
                }
            }
        }
    }

    /***************************************************************************************
     * CIERRE ORDENADO DEL SERVIDOR
     ***************************************************************************************/
    close(sd);
    return 0;
}


/***************************************************************************************
 * FUNCIÓN: salirCliente
 * -------------------------------------------------------------------------------------
 * Libera todos los recursos asociados a un cliente cuando este se desconecta o cierra
 * sesión. Se encarga de:
 *   - Desmarcar al usuario como conectado.
 *   - Cerrar su socket y eliminarlo del conjunto de descriptores.
 *   - Finalizar cualquier partida en la que participara.
 ***************************************************************************************/
void salirCliente(int socket, fd_set * readfds) {
    if (socket <= 0) return;  // Validación de seguridad

    // 1) Si el cliente estaba validado, liberar la sesión del usuario asociado
    if (clientesValidados[socket]) {
        // Recuperamos el nombre del usuario para identificarlo
        if (nombreClientes[socket][0] != '\0') {
            for (int u = 0; u < numUsuarios; u++) {
                if (strcmp(usuarios[u].nombre, nombreClientes[socket]) == 0) {
                    usuarioConectado[u] = 0;  // Marcamos al usuario como desconectado
                    printf("[INFO] Sesión liberada: %s (fd=%d)\n", usuarios[u].nombre, socket);
                    break;
                }
            }
        } else {
            // Si no hay nombre, verificamos si había un intento de sesión pendiente
            if (pendingUsuarioIndex[socket] != -1) {
                int idx = pendingUsuarioIndex[socket];
                if (idx >= 0 && idx < numUsuarios) {
                    usuarioConectado[idx] = 0;
                    printf("[INFO] Limpiada posible sesión pendiente: %s (fd=%d)\n", usuarios[idx].nombre, socket);
                }
            }
        }
    }

    // 2) Notificamos al cliente su cierre de sesión (opcional)
    send(socket, "+Ok. Sesión cerrada. Hasta luego.\n",
         strlen("+Ok. Sesión cerrada. Hasta luego.\n"), 0);

    // Limpiamos el estado asociado al descriptor antes de cerrarlo
    clientesValidados[socket] = 0;
    nombreClientes[socket][0] = '\0';
    pendingUsuarioIndex[socket] = -1;

    // 3) Cerramos el socket y lo retiramos del conjunto de lectura
    close(socket);
    FD_CLR(socket, readfds);

    // 4) Si el jugador participaba en una partida activa, la terminamos
    int idxPartida = buscarPartidaPorJugador(socket);
    if (idxPartida != -1) {
        struct Partida *p = &partidas[idxPartida];
        int socketOponente = (p->jugador1 == socket) ? p->jugador2 : p->jugador1;
        if (socketOponente > 0) {
            send(socketOponente,
                 "+Ok. Tu oponente ha abandonado la partida\n",
                 strlen("+Ok. Tu oponente ha abandonado la partida\n"), 0);
        }
        p->activa = 0;  // Marcamos la partida como finalizada
        printf("[INFO] Partida %d finalizada por abandono del jugador fd=%d\n", idxPartida, socket);
    }
}


/***************************************************************************************
 * FUNCIÓN: manejador
 * -------------------------------------------------------------------------------------
 * Manejador de la señal SIGINT (Ctrl+C).
 * En lugar de cerrar bruscamente el servidor, muestra un mensaje informativo al usuario
 * y sugiere finalizar mediante el comando "SALIR" para garantizar un cierre limpio.
 ***************************************************************************************/
void manejador(int signum) {
    printf("\n[INFO] Señal SIGINT recibida. Pulse 'SALIR' para cerrar limpiamente "
           "o Ctrl+C de nuevo para forzar.\n");
    signal(SIGINT, manejador); // Reinstala el manejador (buena práctica en C)
}


/***************************************************************************************
 * FUNCIÓN: cargarUsuarios
 * -------------------------------------------------------------------------------------
 * Carga desde el archivo de texto todos los usuarios registrados en el sistema.
 * Cada línea del fichero tiene el formato: nombre password
 * Si el fichero no existe, simplemente informa y continúa.
 ***************************************************************************************/
void cargarUsuarios() {
    FILE *f = fopen(FICHERO_USUARIOS, "r");
    if (!f) {
        printf("[INFO] No existe '%s'. Se creará al registrar nuevos usuarios.\n", FICHERO_USUARIOS);
        return;
    }

    numUsuarios = 0;
    // Leemos línea a línea hasta llenar el array o llegar al final del fichero
    while (fscanf(f, "%s %s",
                  usuarios[numUsuarios].nombre,
                  usuarios[numUsuarios].password) == 2) {
        numUsuarios++;
        if (numUsuarios >= MAX_USUARIOS) break;
    }
    fclose(f);

    printf("[INFO] %d usuarios cargados desde '%s'\n", numUsuarios, FICHERO_USUARIOS);
}


/***************************************************************************************
 * FUNCIÓN: guardarUsuario
 * -------------------------------------------------------------------------------------
 * Añade un nuevo usuario al fichero de texto de usuarios.
 * Se abre el fichero en modo "append" para no sobrescribir los registros existentes.
 ***************************************************************************************/
void guardarUsuario(const char *nombre, const char *password) {
    FILE *f = fopen(FICHERO_USUARIOS, "a");
    if (!f) {
        perror("No se pudo abrir fichero usuarios");
        return;
    }
    fprintf(f, "%s %s\n", nombre, password);
    fclose(f);

    printf("[INFO] Usuario '%s' guardado en '%s'\n", nombre, FICHERO_USUARIOS);
}


/***************************************************************************************
 * FUNCIÓN: buscarPartidaPorJugador
 * -------------------------------------------------------------------------------------
 * Busca una partida activa en la que participe el jugador identificado por el descriptor
 * de socket especificado. Devuelve el índice de la partida o -1 si no participa en ninguna.
 ***************************************************************************************/
int buscarPartidaPorJugador(int socket) {
    for (int i = 0; i < MAX_PARTIDAS; i++) {
        if (partidas[i].activa &&
           (partidas[i].jugador1 == socket || partidas[i].jugador2 == socket))
            return i;
    }
    return -1;
}


/***************************************************************************************
 * FUNCIÓN: procesarTirarDados
 * -------------------------------------------------------------------------------------
 * Gestiona la acción del jugador al lanzar uno o dos dados.
 * Se actualiza la puntuación y el estado de turno. Si el jugador supera el número
 * objetivo, queda automáticamente “plantado”.
 ***************************************************************************************/
void procesarTirarDados(int socket, int numDados) {
    int idx = buscarPartidaPorJugador(socket);
    if (idx == -1) {
        send(socket, "-Err. No estás en partida\n", strlen("-Err. No estás en partida\n"), 0);
        return;
    }

    struct Partida *p = &partidas[idx];
    int esJugador1 = (socket == p->jugador1);
    int *plantado = esJugador1 ? &p->plantado1 : &p->plantado2;

    // Comprobaciones de validez antes del lanzamiento
    if (*plantado) {
        send(socket, "-Err. Ya te has plantado, no puedes tirar dados\n", strlen("-Err. Ya te has plantado, no puedes tirar dados\n"), 0);
        return;
    }
    if ((p->turnoActual == 1 && !esJugador1) || (p->turnoActual == 2 && esJugador1)) {
        send(socket, "-Err. No es tu turno\n", strlen("-Err. No es tu turno\n"), 0);
        return;
    }

    // Referencias a variables según el jugador
    int *puntuacion = esJugador1 ? &p->puntuacion1 : &p->puntuacion2;
    int *dadoPrevio = esJugador1 ? &p->dadoAnterior1 : &p->dadoAnterior2;
    int *dadoOponente = esJugador1 ? &p->dadoAnterior2 : &p->dadoAnterior1;
    int *igual = esJugador1 ? &p->igual1 : &p->igual2;
    int *perdedor = esJugador1 ? &p->perdedor1 : &p->perdedor2;
    int socketOponente = esJugador1 ? p->jugador2 : p->jugador1;

    // Lanzamiento aleatorio de dados
    int valor1 = (rand() % 6) + 1;
    int valor2 = (rand() % 6) + 1;
    int suma = (numDados == 2) ? (valor1 + valor2) : valor1;

    *puntuacion += suma;
    *dadoPrevio = suma;

    char msg[MSG_SIZE+1];

    // Si alcanza el número exacto -> gana
    if (*puntuacion == p->numeroObjetivo) {
        *igual = 1;
        // Enviamos los resultados del lanzamiento
        if (numDados == 1){
            snprintf(msg, sizeof(msg), "+Ok [dado 1, %d] Total: %d | Oponente: %d | Objetivo: %d\n", valor1, *puntuacion, *dadoOponente, p->numeroObjetivo);
        }
        else if(numDados == 2){
            snprintf(msg, sizeof(msg), "+Ok [dado 1, %d; dado 2, %d] Total: %d | Oponente: %d | Objetivo: %d\n", valor1, valor2, *puntuacion, *dadoOponente, p->numeroObjetivo);
        }
        send(socket, msg, strlen(msg), 0);
        sprintf(msg, "+Ok. Has alcanzado el número objetivo %d. Has ganado la partida.\n", p->numeroObjetivo);
        send(socket, msg, strlen(msg), 0);

        sprintf(msg, "-Ok. El jugador %s ha alcanzado el objetivo. Has perdido la partida.\n", esJugador1 ? p->nombreJugador1 : p->nombreJugador2);
        send(socketOponente, msg, strlen(msg), 0);

        printf("[INFO] %s ha ganado al alcanzar el objetivo exacto. (%d)\n", esJugador1 ? p->nombreJugador1 : p->nombreJugador2, p->numeroObjetivo);
        p->activa = 0;
        return;

    }

    // Si el jugador supera el número objetivo, se planta automáticamente
    if (*puntuacion > p->numeroObjetivo) {
        *perdedor = 1;
        sprintf(msg, "-Err. Te has pasado del objetivo (%d). Has perdido automáticamente.\n", p->numeroObjetivo);
        send(socket, msg, strlen(msg), 0);

        sprintf(msg, "+Ok. El jugador %s se ha pasado del objetivo. Has ganado la partida.\n", esJugador1 ? p->nombreJugador1 : p->nombreJugador2);
        send(socketOponente, msg, strlen(msg), 0);

        printf("[INFO] %s se pasó del objetivo. Gana %s\n", esJugador1 ? p->nombreJugador1 : p->nombreJugador2, esJugador1 ? p->nombreJugador2 : p->nombreJugador1);
        p->activa = 0;
        *plantado = 1;
        return;
    } else {
        // Enviamos los resultados del lanzamiento
        if (numDados == 1)
            snprintf(msg, sizeof(msg),
                     "+Ok [dado 1, %d] Total: %d | Oponente: %d | Objetivo: %d\n",
                     valor1, *puntuacion, *dadoOponente, p->numeroObjetivo);
        else
            snprintf(msg, sizeof(msg),
                     "+Ok [dado 1, %d; dado 2, %d] Total: %d | Oponente: %d | Objetivo: %d\n",
                     valor1, valor2, *puntuacion, *dadoOponente, p->numeroObjetivo);
        send(socket, msg, strlen(msg), 0);
    }

    // Cambio de turno (solo si el oponente no está plantado)
    if (esJugador1) {
        if (!p->plantado2) p->turnoActual = 2;
    } else {
        if (!p->plantado1) p->turnoActual = 1;
    }

    // Notificamos al oponente si puede jugar
    if (socketOponente > 0 && !(esJugador1 ? p->plantado2 : p->plantado1)) {
        send(socketOponente, "+Ok. Es tu turno\n", strlen("+Ok. Es tu turno\n"), 0);
    }
}


/***************************************************************************************
 * FUNCIÓN: procesarNoTirar
 * -------------------------------------------------------------------------------------
 * Permite al jugador pasar su turno sin lanzar dados.
 * Se lleva un contador de turnos consecutivos sin tirar (máximo 3).
 * Si no supera el límite, el turno pasa al oponente.
 ***************************************************************************************/
void procesarNoTirar(int socket) {
    int idx = buscarPartidaPorJugador(socket);
    if (idx == -1) {
        send(socket, "-Err. No estás en partida\n", 40, 0);
        return;
    }

    struct Partida *p = &partidas[idx];
    int esJugador1 = (socket == p->jugador1);
    int *turnos = esJugador1 ? &p->turnosSinTirar1 : &p->turnosSinTirar2;
    int socketOponente = esJugador1 ? p->jugador2 : p->jugador1;

    (*turnos)++;

    // Si se excede el número máximo de turnos sin tirar, se ignora la acción
    if (*turnos > 3) {
        send(socket, "-Err. Límite de NO-TIRAR-DADOS alcanzado. No pasas turno.\n", 70, 0);
        return;
    }

    // Confirmación al jugador
    send(socket, "+Ok. Turno pasado\n", 40, 0);

    // Cambio de turno si el oponente aún no se ha plantado
    if (esJugador1) {
        if (!p->plantado2) p->turnoActual = 2;
    } else {
        if (!p->plantado1) p->turnoActual = 1;
    }

    if (!(esJugador1 ? p->plantado2 : p->plantado1)) {
        send(socketOponente, "+Ok. Es tu turno\n", 30, 0);
    }
}


/***************************************************************************************
 * FUNCIÓN: procesarPlantarme
 * -------------------------------------------------------------------------------------
 * Gestiona la acción del jugador al “plantarse”.
 * Si ambos jugadores se han plantado, la partida finaliza y se declara el ganador.
 ***************************************************************************************/
void procesarPlantarme(int socket) {
    int idx = buscarPartidaPorJugador(socket);
    if (idx == -1) {
        send(socket, "-Err. No estás en partida\n", strlen("-Err. No estás en partida\n"), 0);
        return;
    }

    struct Partida *p = &partidas[idx];
    int esJugador1 = (socket == p->jugador1);
    int *plantado = esJugador1 ? &p->plantado1 : &p->plantado2;
    int *plantadoOponente = esJugador1 ? &p->plantado2 : &p->plantado1;
    int socketOponente = esJugador1 ? p->jugador2 : p->jugador1;

    // Si el jugador ya estaba plantado, se ignora el comando
    if (*plantado) {
        send(socket, "-Err. Ya te has plantado\n", strlen("-Err. Ya te has plantado\n"), 0);
        return;
    }

    *plantado = 1;  // Marcamos el estado de plantado

    char msg[200];
    // Si el oponente aún no se ha plantado, se continúa la partida
    if (!(*plantadoOponente)) {
        snprintf(msg, sizeof(msg), "+Ok. %s se ha plantado. Esperando que %s finalice su turno.\n", esJugador1 ? p->nombreJugador1 : p->nombreJugador2, esJugador1 ? p->nombreJugador2 : p->nombreJugador1);
        send(socket, msg, strlen(msg), 0);

        snprintf(msg, sizeof(msg),"+Ok. %s se ha plantado.\n", esJugador1 ? p->nombreJugador1 : p->nombreJugador2);
        if (socketOponente > 0) {
            send(socketOponente, msg, strlen(msg), 0);
        }
    }
    // Si ambos se han plantado, determinamos el resultado final
    else {
        if (p->puntuacion1 > p->puntuacion2)
            snprintf(msg, sizeof(msg), "+Ok. %s ha ganado la partida\n", p->nombreJugador1);
        else if (p->puntuacion2 > p->puntuacion1)
            snprintf(msg, sizeof(msg), "+Ok. %s ha ganado la partida\n", p->nombreJugador2);
        else
            snprintf(msg, sizeof(msg), "+Ok. Empate entre %s y %s\n", p->nombreJugador1, p->nombreJugador2);

        if (p->jugador1 > 0) send(p->jugador1, msg, strlen(msg), 0);
        if (p->jugador2 > 0) send(p->jugador2, msg, strlen(msg), 0);

        p->activa = 0; // Finalizamos la partida
        return;
    }

    // Si solo un jugador se ha plantado, el turno pasa al otro
    if (!(*plantadoOponente))
        p->turnoActual = esJugador1 ? 2 : 1;
}

