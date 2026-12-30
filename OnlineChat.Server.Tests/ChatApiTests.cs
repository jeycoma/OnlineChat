using System.Net;
using System.Net.Http.Headers;
using System.Net.Http.Json;
using System.Text.Json;
using Microsoft.AspNetCore.Hosting;
using Microsoft.AspNetCore.Mvc.Testing;
using Microsoft.Data.Sqlite;
using OnlineChat.Server;

namespace OnlineChat.Server.Tests;

public sealed class ChatApiTests
{
    [Fact]
    public async Task RegistrationRejectsDuplicateEmailAndUsername()
    {
        using var factory = new ChatApiFactory();
        using var client = factory.CreateClient();

        using var first = await RegisterAsync(client, "first@example.test", "first_user");
        Assert.Equal(HttpStatusCode.OK, first.StatusCode);

        using var duplicateUsername = await client.PostAsJsonAsync("/api/auth/register", new
        {
            email = "second@example.test",
            displayName = "Second",
            username = "first_user",
            password = "StrongPass1!"
        });
        Assert.Equal(HttpStatusCode.Conflict, duplicateUsername.StatusCode);

        using var duplicateEmail = await client.PostAsJsonAsync("/api/auth/register", new
        {
            email = "first@example.test",
            displayName = "Third",
            username = "third_user",
            password = "StrongPass1!"
        });
        Assert.Equal(HttpStatusCode.Conflict, duplicateEmail.StatusCode);
    }

    [Fact]
    public async Task ProfileAndPasswordCanBeUpdated()
    {
        using var factory = new ChatApiFactory();
        using var client = factory.CreateClient();
        using var registration = await RegisterAsync(client, "profile@example.test", "profile_user");
        using var registrationJson = await registration.Content.ReadFromJsonAsync<JsonDocument>();
        client.DefaultRequestHeaders.Authorization =
            new AuthenticationHeaderValue("Bearer", registrationJson!.RootElement.GetProperty("token").GetString());

        using var profile = await client.PutAsJsonAsync("/api/users/me", new
        {
            displayName = "Updated Name",
            username = "updated_user"
        });
        Assert.Equal(HttpStatusCode.OK, profile.StatusCode);
        using var profileJson = await profile.Content.ReadFromJsonAsync<JsonDocument>();
        Assert.Equal("Updated Name", profileJson!.RootElement.GetProperty("displayName").GetString());
        Assert.Equal("updated_user", profileJson.RootElement.GetProperty("username").GetString());

        using var passwordChange = await client.PutAsJsonAsync("/api/users/me/password", new
        {
            currentPassword = "StrongPass1!",
            newPassword = "AnotherStrong2!"
        });
        Assert.Equal(HttpStatusCode.NoContent, passwordChange.StatusCode);

        using var login = await client.PostAsJsonAsync("/api/auth/login", new
        {
            email = "profile@example.test",
            password = "AnotherStrong2!"
        });
        Assert.Equal(HttpStatusCode.OK, login.StatusCode);
    }

    [Fact]
    public async Task RepeatedFailedLoginsLockTheAccountTemporarily()
    {
        using var factory = new ChatApiFactory();
        using var client = factory.CreateClient();
        using var registration = await RegisterAsync(client, "locked@example.test", "locked_user");
        Assert.Equal(HttpStatusCode.OK, registration.StatusCode);

        for (var attempt = 0; attempt < 5; attempt++)
        {
            using var failedLogin = await client.PostAsJsonAsync("/api/auth/login", new
            {
                email = "locked@example.test",
                password = "IncorrectPassword1!"
            });
            Assert.Equal(HttpStatusCode.Unauthorized, failedLogin.StatusCode);
        }

        using var lockedLogin = await client.PostAsJsonAsync("/api/auth/login", new
        {
            email = "locked@example.test",
            password = "StrongPass1!"
        });
        Assert.Equal(HttpStatusCode.Unauthorized, lockedLogin.StatusCode);
    }

    [Fact]
    public async Task ConversationMessagesAreMemberOnlyAndImmutable()
    {
        using var factory = new ChatApiFactory();
        using var firstClient = factory.CreateClient();
        using var secondClient = factory.CreateClient();
        using var outsiderClient = factory.CreateClient();
        var first = await RegisterAndAuthorizeAsync(firstClient, "one@example.test", "one_user");
        var second = await RegisterAndAuthorizeAsync(secondClient, "two@example.test", "two_user");
        await RegisterAndAuthorizeAsync(outsiderClient, "outsider@example.test", "outsider");

        using var create = await firstClient.PostAsJsonAsync("/api/conversations", new { username = "two_user" });
        Assert.Equal(HttpStatusCode.OK, create.StatusCode);
        using var createJson = await create.Content.ReadFromJsonAsync<JsonDocument>();
        var conversationId = createJson!.RootElement.GetProperty("id").GetString();

        using var createAgain = await firstClient.PostAsJsonAsync("/api/conversations", new { username = "two_user" });
        using var createAgainJson = await createAgain.Content.ReadFromJsonAsync<JsonDocument>();
        Assert.Equal(conversationId, createAgainJson!.RootElement.GetProperty("id").GetString());

        using var conversationList = await firstClient.GetAsync("/api/conversations");
        Assert.Equal(HttpStatusCode.OK, conversationList.StatusCode);
        using var conversationListJson = await conversationList.Content.ReadFromJsonAsync<JsonDocument>();
        Assert.Equal(conversationId, conversationListJson!.RootElement[0].GetProperty("id").GetString());
        Assert.Equal("two_user", conversationListJson.RootElement[0]
            .GetProperty("otherUser").GetProperty("username").GetString());

        using var sent = await firstClient.PostAsJsonAsync(
            $"/api/conversations/{conversationId}/messages", new { text = "Halo!" });
        Assert.Equal(HttpStatusCode.Created, sent.StatusCode);

        using var history = await secondClient.GetAsync($"/api/conversations/{conversationId}/messages");
        Assert.Equal(HttpStatusCode.OK, history.StatusCode);
        using var historyJson = await history.Content.ReadFromJsonAsync<JsonDocument>();
        Assert.Equal("Halo!", historyJson!.RootElement[0].GetProperty("text").GetString());
        Assert.Equal(first.UserId, historyJson.RootElement[0].GetProperty("senderId").GetString());

        using var edit = await firstClient.PutAsJsonAsync(
            $"/api/conversations/{conversationId}/messages", new { text = "Edited" });
        Assert.Equal(HttpStatusCode.MethodNotAllowed, edit.StatusCode);

        using var outsiderHistory = await outsiderClient.GetAsync(
            $"/api/conversations/{conversationId}/messages");
        Assert.Equal(HttpStatusCode.NotFound, outsiderHistory.StatusCode);
        Assert.NotEqual(first.UserId, second.UserId);
    }

    private static async Task<HttpResponseMessage> RegisterAsync(
        HttpClient client,
        string email,
        string username) =>
        await client.PostAsJsonAsync("/api/auth/register", new
        {
            email,
            displayName = username,
            username,
            password = "StrongPass1!"
        });

    private static async Task<TestUser> RegisterAndAuthorizeAsync(
        HttpClient client,
        string email,
        string username)
    {
        using var response = await RegisterAsync(client, email, username);
        Assert.Equal(HttpStatusCode.OK, response.StatusCode);
        using var json = await response.Content.ReadFromJsonAsync<JsonDocument>();
        var user = json!.RootElement.GetProperty("user");
        var result = new TestUser(
            user.GetProperty("id").GetString()!,
            json.RootElement.GetProperty("token").GetString()!);
        client.DefaultRequestHeaders.Authorization = new AuthenticationHeaderValue("Bearer", result.Token);
        return result;
    }

    private sealed record TestUser(string UserId, string Token);

    private sealed class ChatApiFactory : WebApplicationFactory<Program>
    {
        private const string TestConnectionString = "Data Source=onlinechat-test;Mode=Memory;Cache=Shared";
        private readonly SqliteConnection _connection = new(TestConnectionString);

        static ChatApiFactory()
        {
            Environment.SetEnvironmentVariable("ConnectionStrings__ChatDatabase", TestConnectionString);
            Environment.SetEnvironmentVariable("Jwt__Key", "test-only-signing-key-that-is-long-enough-123456789");
            Environment.SetEnvironmentVariable("ASPNETCORE_ENVIRONMENT", "Testing");
        }

        public ChatApiFactory()
        {
            _connection.Open();
        }

        protected override void ConfigureWebHost(IWebHostBuilder builder)
        {
            builder.UseEnvironment("Testing");
        }

        protected override void Dispose(bool disposing)
        {
            base.Dispose(disposing);
            if (disposing)
            {
                _connection.Dispose();
            }
        }
    }
}
