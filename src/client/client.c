#include <arpa/inet.h>
#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#include "../../include/ui.h"


#define SERVER_PORT 8888
#define MESSAGE_LEN 1024
#define FILE_NAME_LEN 255
#define CWD_SIZE 4096
#define CWD_RESPONSE_SIZE (CWD_SIZE + 6)
/* A choisir : taille des blocs partagee avec le serveur (4096 octets ici). */
/* A choisir si le mode -z est ajoute : bibliotheque (piste : zlib). */
#define BLOCK_SIZE 4096

static int send_all(int sock, const void *buffer, size_t length)
{
	const unsigned char *data = buffer;
	size_t sent = 0;

	while (sent < length) {
		ssize_t result = send(sock, data + sent, length - sent, MSG_NOSIGNAL);

		if (result < 0 && errno == EINTR) {
			continue;
		}
		if (result <= 0) {
			return -1;
		}
		sent += (size_t)result;
	}
	return 0;
}

static int receive_all(int sock, void *buffer, size_t length)
{
	unsigned char *data = buffer;
	size_t received = 0;

	while (received < length) {
		ssize_t result = recv(sock, data + received, length - received, 0);

		if (result < 0 && errno == EINTR) {
			continue;
		}
		if (result <= 0) {
			return -1;
		}
		received += (size_t)result;
	}
	return 0;
}

static int receive_line(int sock, char *line, size_t capacity)
{
	size_t length = 0;

	while (length + 1 < capacity) {
		char character;

		if (receive_all(sock, &character, 1) < 0) {
			return -1;
		}
		if (character == '\n') {
			line[length] = '\0';
			return 0;
		}
		line[length++] = character;
	}
	errno = EMSGSIZE;
	return -1;
}

static void free_server_files(UIFileEntry *files, size_t count)
{
	if (files == NULL) {
		return;
	}
	for (size_t i = 0; i < count; ++i) {
		free(files[i].name);
	}
	free(files);
}

/* Recupere les entrees distantes pour les afficher dans le panneau serveur. */
static int receive_server_files(int sock, UIFileEntry **files,
				int *file_count)
{
	char response[MESSAGE_LEN];
	char *end;
	unsigned long parsed_count;
	int count;

	if (receive_line(sock, response, sizeof(response)) < 0) {
		fprintf(stderr, "Reception de la liste distante impossible.\n");
		return -1;
	}
	if (strncmp(response, "550 ", 4) == 0) {
		fprintf(stderr, "Serveur: %s\n", response);
		return -1;
	}
	if (strncmp(response, "LIST ", 5) != 0) {
		fprintf(stderr, "Reponse invalide du serveur pour la liste distante.\n");
		return -1;
	}
	if (response[5] == '\0') {
		fprintf(stderr, "Nombre d'elements invalide dans la liste distante.\n");
		return -1;
	}
	for (char *p = response + 5; *p != '\0'; ++p) {
		if (*p < '0' || *p > '9') {
			fprintf(stderr, "Nombre d'elements invalide dans la liste distante.\n");
			return -1;
		}
	}

	errno = 0;
	parsed_count = strtoul(response + 5, &end, 10);
	if (errno == ERANGE || *end != '\0' || parsed_count > INT_MAX) {
		fprintf(stderr, "Nombre d'elements invalide dans la liste distante.\n");
		return -1;
	}
	count = (int)parsed_count;
	*files = calloc((size_t)count, sizeof(**files));
	if (count > 0 && *files == NULL) {
		perror("Allocation de la liste distante impossible");
		return -1;
	}

	for (int i = 0; i < count; ++i) {
		uint8_t type;
		uint32_t network_size[2];
		uint32_t network_name_length;
		uint32_t name_length;

		if (receive_all(sock, &type, sizeof(type)) < 0 ||
		    receive_all(sock, network_size, sizeof(network_size)) < 0 ||
		    receive_all(sock, &network_name_length,
				sizeof(network_name_length)) < 0) {
			fprintf(stderr, "Reception d'une entree distante impossible.\n");
			free_server_files(*files, (size_t)count);
			*files = NULL;
			return -1;
		}
		name_length = ntohl(network_name_length);
		if (name_length == 0 || name_length > FILE_NAME_LEN) {
			fprintf(stderr, "Nom invalide dans la liste distante.\n");
			free_server_files(*files, (size_t)count);
			*files = NULL;
			return -1;
		}

		(*files)[i].name = malloc((size_t)name_length + 1);
		if ((*files)[i].name == NULL) {
			perror("Allocation d'un nom distant impossible");
			free_server_files(*files, (size_t)count);
			*files = NULL;
			return -1;
		}
		if (receive_all(sock, (*files)[i].name, name_length) < 0 ||
		    memchr((*files)[i].name, '\0', name_length) != NULL) {
			fprintf(stderr, "Reception d'un nom distant invalide.\n");
			free_server_files(*files, (size_t)count);
			*files = NULL;
			return -1;
		}
		(*files)[i].name[name_length] = '\0';
		(*files)[i].type = (char)type;
		(*files)[i].size =
			((uint64_t)ntohl(network_size[0]) << 32) |
			(uint64_t)ntohl(network_size[1]);
		if ((*files)[i].type != 'D' && (*files)[i].type != 'F' &&
		    (*files)[i].type != 'L') {
			(*files)[i].type = '?';
		}
	}

	*file_count = count;
	return 0;
}

/* Actualise le panneau serveur apres un envoi depuis l'interface. */
static int refresh_server_files(int sock, UIFileEntry **files, int *file_count)
{
	static const char list_command[] = "LIST\n";
	UIFileEntry *updated_files = NULL;
	int updated_count = 0;

	if (send_all(sock, list_command, sizeof(list_command) - 1) < 0) {
		perror("Actualisation de la liste distante impossible");
		return -1;
	}
	if (receive_server_files(sock, &updated_files, &updated_count) < 0) {
		return -1;
	}

	free_server_files(*files, (size_t)*file_count);
	*files = updated_files;
	*file_count = updated_count;
	return 0;
}

static const char *file_name_from_path(const char *path)
{
	const char *file_name = path;
	const char *separator = strrchr(path, '/');
	const char *windows_separator = strrchr(path, '\\');

	if (separator != NULL && separator + 1 > file_name) {
		file_name = separator + 1;
	}
	if (windows_separator != NULL && windows_separator + 1 > file_name) {
		file_name = windows_separator + 1;
	}
	return file_name;
}

static int valid_file_name(const char *file_name)
{
	size_t length = strlen(file_name);

	if (length == 0 || length > FILE_NAME_LEN ||
	    strcmp(file_name, ".") == 0 || strcmp(file_name, "..") == 0) {
		return 0;
	}
	for (size_t i = 0; i < length; ++i) {
		unsigned char character = (unsigned char)file_name[i];

		if (character <= 0x20 || character == 0x7f ||
		    character == '/' || character == '\\') {
			return 0;
		}
	}
	return 1;
}

static int upload_file(int sock, const char *path)
{
	FILE *input = fopen(path, "rb");
	struct stat file_info;
	const char *file_name;
	char command[MESSAGE_LEN];
	char response[MESSAGE_LEN];
	uint64_t remaining;
	int command_length;

	if (input == NULL) {
		perror("Impossible d'ouvrir le fichier");
		return 0;
	}
	if (fstat(fileno(input), &file_info) < 0 || !S_ISREG(file_info.st_mode) ||
	    file_info.st_size < 0) {
		fprintf(stderr, "La source doit etre un fichier regulier lisible.\n");
		fclose(input);
		return 0;
	}

	file_name = file_name_from_path(path);
	/* A choisir : encodage des noms avec espaces (refuses provisoirement). */
	if (!valid_file_name(file_name)) {
		fprintf(stderr, "Nom refuse: utilisez un nom simple sans espaces.\n");
		fclose(input);
		return 0;
	}

	/* A choisir : format de la commande de transfert (PUT <taille> <nom>). */
	command_length = snprintf(command, sizeof(command), "PUT %" PRIu64 " %s\n",
				  (uint64_t)file_info.st_size, file_name);
	if (command_length < 0 || (size_t)command_length >= sizeof(command) ||
	    send_all(sock, command, (size_t)command_length) < 0) {
		perror("Envoi de la commande impossible");
		fclose(input);
		return -1;
	}

	if (receive_line(sock, response, sizeof(response)) < 0) {
		perror("Reception de la reponse impossible");
		fclose(input);
		return -1;
	}
	if (strncmp(response, "150 ", 4) != 0) {
		printf("Serveur: %s\n", response);
		fclose(input);
		return 0;
	}

	remaining = (uint64_t)file_info.st_size;
	while (remaining > 0) {
		unsigned char buffer[BLOCK_SIZE];
		size_t block_length = remaining < BLOCK_SIZE
					      ? (size_t)remaining
					      : BLOCK_SIZE;
		uint32_t network_length = htonl((uint32_t)block_length);

		if (fread(buffer, 1, block_length, input) != block_length) {
			fprintf(stderr, "Erreur de lecture du fichier source.\n");
			fclose(input);
			return -1;
		}
		if (send_all(sock, &network_length, sizeof(network_length)) < 0 ||
		    send_all(sock, buffer, block_length) < 0) {
			perror("Envoi du bloc impossible");
			fclose(input);
			return -1;
		}
		remaining -= block_length;
	}
	fclose(input);

	{
		uint32_t end_marker = 0;

		if (send_all(sock, &end_marker, sizeof(end_marker)) < 0) {
			perror("Envoi de la fin de transfert impossible");
			return -1;
		}
	}

	if (receive_line(sock, response, sizeof(response)) < 0) {
		perror("Reception du resultat impossible");
		return -1;
	}
	printf("Serveur: %s\n", response);
	return 0;
}

int main(void)
{
	
	int sock;
	struct sockaddr_in server_address;
	char path[MESSAGE_LEN];
	char cwd_response[CWD_RESPONSE_SIZE];
	char server_cwd[CWD_SIZE];
	UIFileEntry *server_files = NULL;
	int server_file_count = 0;

	sock = socket(AF_INET, SOCK_STREAM, 0);
	if (sock < 0) {
		perror("Creation du socket impossible");
		return 1;
	}

	memset(&server_address, 0, sizeof(server_address));
	server_address.sin_family = AF_INET;
	server_address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	server_address.sin_port = htons(SERVER_PORT);

	if (connect(sock, (struct sockaddr *)&server_address,
		    sizeof(server_address)) < 0) {
		perror("Connexion au serveur impossible");
		close(sock);
		return 1;
	}



	//
	char server_ip[INET_ADDRSTRLEN];

	if (inet_ntop(AF_INET, &server_address.sin_addr,
            server_ip, sizeof(server_ip)) == NULL) {
    	perror("inet_ntop");
    	close(sock);
    	return 1;
	}

	unsigned short port = ntohs(server_address.sin_port);

	if (receive_line(sock, cwd_response, sizeof(cwd_response)) < 0) {
		fprintf(stderr, "Reception du repertoire courant du serveur impossible.\n");
		close(sock);
		return 1;
	}
	if (strncmp(cwd_response, "CWD ", 4) != 0 ||
	    strlen(cwd_response + 4) >= sizeof(server_cwd)) {
		fprintf(stderr, "Reponse invalide du serveur pour son repertoire courant.\n");
		close(sock);
		return 1;
	}
	strcpy(server_cwd, cwd_response + 4);

	{
		static const char list_command[] = "LIST\n";

		/* La liste recue est transmise a l'interface ncurses ci-dessous. */
		if (send_all(sock, list_command, sizeof(list_command) - 1) < 0) {
			perror("Envoi de la commande LIST impossible");
			close(sock);
			return 1;
		}
		if (receive_server_files(sock, &server_files,
					 &server_file_count) < 0) {
			close(sock);
			return 1;
		}
	}
	ui_init(server_cwd, server_ip, port, sock, server_files,
		server_file_count, upload_file, refresh_server_files);
	free_server_files(server_files, (size_t)server_file_count);
	//





	printf("Connecte au serveur sur le port %d.\n", SERVER_PORT);
	while (1) {
		size_t length;

		printf("Fichier a envoyer (q pour quitter): ");
		fflush(stdout);
		if (fgets(path, sizeof(path), stdin) == NULL) {
			break;
		}
		length = strlen(path);
		while (length > 0 &&
		       (path[length - 1] == '\n' || path[length - 1] == '\r')) {
			path[--length] = '\0';
		}
		if (strcmp(path, "q") == 0) {
			static const char quit_command[] = "QUIT\n";
			char response[MESSAGE_LEN];

			if (send_all(sock, quit_command, sizeof(quit_command) - 1) == 0 &&
			    receive_line(sock, response, sizeof(response)) == 0) {
				printf("Serveur: %s\n", response);
			}
			break;
		}
		if (length == 0) {
			continue;
		}
		if (upload_file(sock, path) < 0) {
			break;
		}
	}

	close(sock);
	return 0;
}
