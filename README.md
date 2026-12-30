# OnlineChat

OnlineChat is a Win32 desktop client with an ASP.NET Core 10 API, PostgreSQL storage, JWT authentication, and a SignalR chat hub. The first version supports one-to-one text conversations. Sent messages have no edit or delete endpoint.

## Backend configuration

Install the .NET 10 SDK and provide a PostgreSQL connection string and a private JWT signing key as environment variables. Do not commit these values:

```powershell
$env:ConnectionStrings__ChatDatabase = "Host=<host>;Port=5432;Database=<database>;Username=<user>;Password=<password>;SSL Mode=Require"
$env:Jwt__Key = [Convert]::ToBase64String([Security.Cryptography.RandomNumberGenerator]::GetBytes(48))
$env:ASPNETCORE_URLS = "http://localhost:5080"
dotnet run --project .\OnlineChat.Server\OnlineChat.Server.csproj
```

The server applies EF Core migrations at startup. The configured database must already exist and be reachable. Use a secret manager or the host's secret environment settings for deployment. Host the API behind HTTPS in production.

Set `ONLINECHAT_API_URL` before starting the desktop app if the API is not at `http://localhost:5080`:

```powershell
$env:ONLINECHAT_API_URL = "https://<your-api-host>"
```

Build the desktop client from Visual Studio using the x64 configuration. The desktop client uses WinHTTP for API requests.

## API overview

- `POST /api/auth/register` and `POST /api/auth/login`
- `GET /api/users/me`, `PUT /api/users/me`, `PUT /api/users/me/password`
- `GET /api/users/search?username=<prefix>`
- `GET|POST /api/conversations`
- `GET|POST /api/conversations/{id}/messages` (`GET` accepts `limit` and an optional `before` timestamp)
- SignalR hub: `/hubs/chat` (`JoinConversation`, `MessageReceived`)
- Health check: `/health`

Passwords are managed and hashed by ASP.NET Core Identity. JWTs expire after 12 hours. The native client's current message refresh uses a short polling interval; the backend also broadcasts new messages over SignalR.
