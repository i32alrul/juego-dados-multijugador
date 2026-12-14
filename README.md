# Juego de dados multijugador en red

Juego por turnos cliente-servidor en C con sockets TCP (práctica de Redes). Cada partida tiene un número objetivo: los jugadores tiran uno o dos dados y gana quien lo alcanza o se queda más cerca sin pasarse.

## Características

- Registro e inicio de sesión de usuarios
- Varias partidas simultáneas
- Varios clientes atendidos con `select()`

## Compilación y ejecución (Linux)

```
gcc servidor.c -o servidor
gcc cliente.c -o cliente
./servidor
./cliente
```

El servidor escucha en el puerto 1865 y el cliente se conecta a `127.0.0.1`.

## Comandos

| Comando | Acción |
|---|---|
| `REGISTRO -u <usuario> -p <clave>` | Crear una cuenta |
| `USUARIO <usuario>` y `PASSWORD <clave>` | Iniciar sesión |
| `INICIAR-PARTIDA` | Buscar oponente |
| `TIRAR-DADOS <1\|2>` | Tirar uno o dos dados |
| `NO-TIRAR-DADOS` | Pasar el turno (con límite) |
| `PLANTARME` | Plantarse |
| `SALIR` | Salir |
