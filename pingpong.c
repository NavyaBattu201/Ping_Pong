#include <ncurses.h>
#include <pthread.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <arpa/inet.h>
#include <stdio.h>
#include <time.h>


#define WIDTH 80
#define HEIGHT 30
#define OFFSETX 10
#define OFFSETY 5
#define PORT 12345
#define UPDATE_INTERVAL 80000


typedef struct {
    int x, y;
    int dx, dy;
} Ball;
//track the position of the ball
typedef struct {
    int x;
    int width;
} Paddle;

//tracks the position of the paddles
typedef struct {
    Ball ball;
    Paddle paddleA, paddleB;
    int scoreA, scoreB;
} GameState;

GameState game;
int game_running = 1;
int is_server;
int sock;
pthread_mutex_t game_mutex = PTHREAD_MUTEX_INITIALIZER;
void init();
void end_game();
void draw(WINDOW *win);
void *move_ball(void *args);
void update_paddle(int ch);
void reset_ball();
void *network_handler(void *args);
void send_game_state();
void receive_game_state();

int main(int argc, char *argv[]) {
    if (argc < 2) {
        fprintf(stderr, "Usage:\nHost: %s server\nClient: %s client <host_ip>\n", argv[0], argv[0]);
        exit(1);
    }

    srand(time(0));
    is_server = !strcmp(argv[1], "server");
    //initialize the server and client sockets
    if (is_server) {
        struct sockaddr_in server_addr = {
            .sin_family = AF_INET,
            .sin_addr.s_addr = INADDR_ANY,
            .sin_port = htons(PORT)
        };

        int listen_sock = socket(AF_INET, SOCK_STREAM, 0);
        if (listen_sock < 0 || bind(listen_sock, (struct sockaddr*)&server_addr, sizeof(server_addr)) < 0 || 
            listen(listen_sock, 1) < 0) {
            perror("Server setup error");
            close(listen_sock);
            exit(1);
        }

        printf("Waiting for client on port %d...\n", PORT);
        sock = accept(listen_sock, NULL, NULL);
        close(listen_sock);
        if (sock < 0) {
            perror("Accept failed");
            exit(1);
        }
        puts("Client connected!");
    } else {
        if (argc < 3) {
            fprintf(stderr, "Client usage: %s client <server_ip>\n", argv[0]);
            exit(1);
        }

        struct sockaddr_in server_addr = {
            .sin_family = AF_INET,
            .sin_port = htons(PORT)
        };

        if (inet_pton(AF_INET, argv[2], &server_addr.sin_addr) <= 0) {
            fprintf(stderr, "Invalid server address\n");
            exit(1);
        }

        sock = socket(AF_INET, SOCK_STREAM, 0);
        if (sock < 0 || connect(sock, (struct sockaddr*)&server_addr, sizeof(server_addr)) < 0) {
            perror("Client connection failed");
            close(sock);
            exit(1);
        }
        printf("Connected to %s!\n", argv[2]);
    }
    pthread_mutex_lock(&game_mutex);
    //initialize the game state
    game = (GameState){
        .ball = {WIDTH/2, HEIGHT/2, 1, 1},
        .paddleA = {WIDTH/2 - 5, 10},
        .paddleB = {WIDTH/2 - 5, 10},
        .scoreA = 0,
        .scoreB = 0
    };
    pthread_mutex_unlock(&game_mutex);

    init(); 
    pthread_t threads[2];
    pthread_create(&threads[0], NULL, move_ball, NULL); //create the threads to move the ball and handle the network
    pthread_create(&threads[1], NULL, network_handler, NULL);
    while (game_running) {
        int input = getch();
        if (input == 'q') game_running = 0;
        update_paddle(input);
        draw(stdscr);
    }
    for (int i = 0; i < 2; i++) pthread_join(threads[i], NULL);
    end_game();
    close(sock);
    return 0;
}

void init() {
    initscr();
    start_color();
    init_pair(1, COLOR_BLUE, COLOR_WHITE);
    init_pair(2, COLOR_YELLOW, COLOR_YELLOW);
    init_pair(3, COLOR_RED, COLOR_RED);
    timeout(10);
    keypad(stdscr, TRUE);
    curs_set(0);
    noecho();
    cbreak();
}

void end_game() {
    endwin();
    pthread_mutex_destroy(&game_mutex);
}

void draw(WINDOW *win) {
    pthread_mutex_lock(&game_mutex);
    
    clear();
    attron(COLOR_PAIR(1));
    for (int i = OFFSETX; i <= OFFSETX + WIDTH; i++) {
        mvprintw(OFFSETY-1, i, " ");
    }
    //left and right borders
    mvprintw(OFFSETY-1, OFFSETX + 3, "CS3205 NetPong, Ball: %d, %d", game.ball.x, game.ball.y);
    mvprintw(OFFSETY-1, OFFSETX + WIDTH-20, "A: %d - B: %d", game.scoreA, game.scoreB);
    //space between the borders
    for (int i = OFFSETY; i < OFFSETY + HEIGHT; i++) {
        mvprintw(i, OFFSETX, "  ");
        mvprintw(i, OFFSETX + WIDTH - 1, "  ");
    }
    for (int i = OFFSETX; i < OFFSETX + WIDTH; i++) {
        mvprintw(OFFSETY, i, " ");
        mvprintw(OFFSETY + HEIGHT - 1, i, " ");
    }
    attroff(COLOR_PAIR(1));
    
    if (is_server) {
        mvprintw(OFFSETY + game.ball.y, OFFSETX + game.ball.x, "o");
        attron(COLOR_PAIR(3));
        for (int i = 0; i < game.paddleA.width; i++) {
            mvprintw(OFFSETY + HEIGHT - 4, OFFSETX + game.paddleA.x + i, " ");
        }
        attron(COLOR_PAIR(2));
        for (int i = 0; i < game.paddleB.width; i++) {
            mvprintw(OFFSETY + 2, OFFSETX + game.paddleB.x + i, " ");
        }
    } else {
        mvprintw(OFFSETY + (HEIGHT - 1 - game.ball.y), OFFSETX + (WIDTH - 1 - game.ball.x), "o");
        attron(COLOR_PAIR(3));  
        for (int i = 0; i < game.paddleA.width; i++) {
            mvprintw(OFFSETY + 2, OFFSETX + (WIDTH - 1 - game.paddleA.x - i), " ");
        }
        attron(COLOR_PAIR(2));  
        for (int i = 0; i < game.paddleB.width; i++) {
            mvprintw(OFFSETY + HEIGHT - 4, OFFSETX + (WIDTH - 1 - game.paddleB.x - i), " ");
        }
    }
    attroff(COLOR_PAIR(2));
    attroff(COLOR_PAIR(3));
    
    refresh();
    pthread_mutex_unlock(&game_mutex);
}

void *move_ball(void *args) {
    while (game_running) {
        pthread_mutex_lock(&game_mutex);
        
        if (is_server) {
            game.ball.x += game.ball.dx;
            game.ball.y += game.ball.dy;
            //bouncing from the side walls
            if (game.ball.x <= 2 || game.ball.x >= WIDTH - 2) {
                game.ball.dx = -game.ball.dx;
            }
            //if reflecting from the paddleA
            if (game.ball.y == HEIGHT - 4 && 
                game.ball.x > game.paddleA.x - 1 && 
                game.ball.x < game.paddleA.x + game.paddleA.width + 1) {
                game.ball.dy = -game.ball.dy;
            }
            //if reflecting from paddleB
            if (game.ball.y == 3 && 
                game.ball.x > game.paddleB.x - 1 && 
                game.ball.x < game.paddleB.x + game.paddleB.width + 1) {
                game.ball.dy = -game.ball.dy;
            }
            //if ball goes below the paddleA
            if (game.ball.y >= HEIGHT - 3) {
                game.scoreB++;
                reset_ball();
            }
            if (game.ball.y <= 1) {
                game.scoreA++;
                reset_ball();
            }
        }
        
        pthread_mutex_unlock(&game_mutex);
        usleep(UPDATE_INTERVAL);
    }
    return NULL;
}
//update the paddle position based on the keys pressed
void update_paddle(int ch) {
    pthread_mutex_lock(&game_mutex);
    
    if (is_server) {
        if (ch == KEY_LEFT && game.paddleA.x > 2) game.paddleA.x--;
        if (ch == KEY_RIGHT && game.paddleA.x < WIDTH - game.paddleA.width - 2) game.paddleA.x++;
    } else {
        if (ch == KEY_RIGHT && game.paddleB.x > 2) game.paddleB.x--;
        if (ch == KEY_LEFT && game.paddleB.x < WIDTH - game.paddleB.width - 2) game.paddleB.x++;
    }
    
    pthread_mutex_unlock(&game_mutex);
}
//reset the ball to the center
void reset_ball() {
    game.ball.x = WIDTH / 2;
    game.ball.y = HEIGHT / 2;
    game.ball.dx = 1;
    game.ball.dy = 1;
    usleep(500000);
}
//handle the network
void *network_handler(void *args) {
    while (game_running) {
        if (is_server) {
            send_game_state();
            receive_game_state();
        } else {
            receive_game_state();
            send_game_state();
        }
        usleep(UPDATE_INTERVAL);
    }
    return NULL;
}
//send the game state to the client
void send_game_state() {
    GameState send_state;
    
    pthread_mutex_lock(&game_mutex);
    if (is_server) {
        send_state = game;
    } else {
        send_state.paddleB = game.paddleB;
    }
    pthread_mutex_unlock(&game_mutex);
    
    if (send(sock, &send_state, sizeof(GameState), 0) < 0) {
        perror("send failed");
        game_running = 0;
    }
}
//receive the game state from the client
void receive_game_state() {
    GameState recv_state;
    int bytes_received = recv(sock, &recv_state, sizeof(GameState), 0);
    
    if (bytes_received > 0) {
        pthread_mutex_lock(&game_mutex);
        
        if (is_server) {
            game.paddleB = recv_state.paddleB;
        } else {
            game.ball = recv_state.ball;
            game.paddleA = recv_state.paddleA;
            game.scoreA = recv_state.scoreA;
            game.scoreB = recv_state.scoreB;
        }
        
        pthread_mutex_unlock(&game_mutex);
    } else if (bytes_received == 0) {
        game_running = 0;
    } else {
        perror("recv failed");
        game_running = 0;
    }
}
